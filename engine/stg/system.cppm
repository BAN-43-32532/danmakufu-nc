export module dnc.engine.stg.system;
import std;
import dnc.engine.session.presentation;
import dnc.engine.core.type;
import dnc.engine.core.record;
import dnc.engine.script.client;
import dnc.engine.script.vm;
import dnc.engine.script.dialect;
export import dnc.engine.stg.replay;
import dnc.engine.stg.metadata;
import dnc.engine.core.utility;
import dnc.engine.stg.actor;
import dnc.engine.stg.controller;
import dnc.engine.platform.input_map;

namespace ranges = std::ranges;

// --- merged from engine/stg/record.cppm ---

export namespace engine::stg {
class ReplayInformation: public ReplayHeader {
 public:
  enum : std::uint8_t {
    INDEX_ACTIVE    = 0,
    INDEX_DIGIT_MIN = 1,
    INDEX_DIGIT_MAX = 99,
    INDEX_USER      = 100,
  };

  class StageData;

 private:
  runtime::ScriptCommonData                 user_data_;
  std::map<int, std::shared_ptr<StageData>> map_stage_data_;

 public:
  ReplayInformation() = default;
  [[nodiscard]] static auto from_data(ReplayData data) -> std::unique_ptr<ReplayInformation>;

  auto get_path() -> std::string { return path; }

  auto get_player_script_id() -> std::string { return player_id; }

  auto set_player_script_id(std::string input) -> void { player_id = std::move(input); }

  auto get_player_script_file_name() -> std::string { return player_file; }

  auto set_player_script_file_name(std::string input) -> void { player_file = std::move(input); }

  auto get_player_script_replay_name() -> std::string { return player_replay_name; }

  auto set_player_script_replay_name(std::string input) -> void { player_replay_name = std::move(input); }

  auto get_comment() -> std::string { return comment; }

  auto set_comment(std::string text) -> void { comment = std::move(text); }

  auto get_user_name() -> std::string { return user_name; }

  auto set_user_name(std::string input) -> void { user_name = std::move(input); }

  auto get_total_score() -> std::int64_t { return total_score; }

  auto set_total_score(std::int64_t input) -> void { total_score = input; }

  auto get_average_fps() -> double { return average_fps; }

  auto set_average_fps(double input) -> void { average_fps = input; }

  auto get_date_as_string() -> std::string;

  auto set_user_data(std::string const& key, script::ScriptValue const& val) -> void;
  auto get_user_data(std::string const& key) -> script::ScriptValue;
  auto is_user_data_exists(std::string const& key) -> bool;

  auto get_stage_data(int stage) -> std::shared_ptr<StageData> {
    auto it = map_stage_data_.find(stage);
    return it == map_stage_data_.end() ? nullptr : it->second;
  }

  auto set_stage_data(int stage, std::shared_ptr<StageData> data) -> void { map_stage_data_[stage] = std::move(data); }

  auto get_stage_index_list() -> std::vector<int>;

  auto        save_to_file(std::string const& script_path, int index) -> bool;
  static auto create_from_file(std::string const& script_path, std::string const& source_filename)
    -> std::unique_ptr<ReplayInformation>;
  static auto create_from_file(std::string const& path) -> std::unique_ptr<ReplayInformation>;
};

class ReplayInformation::StageData: public StageReplayData {
 public:
  StageData();
  // Keep snapshots in the VM value domain until the destination format is known.
  auto import_areas(bool typed) -> bool;
  auto export_areas(StageReplayData& target, bool typed) -> bool;

  auto get_main_script_id() -> std::string { return main_id; }

  auto set_main_script_id(std::string input) -> void { main_id = std::move(input); }

  auto get_main_script_name() -> std::string { return main_name; }

  auto set_main_script_name(std::string input) -> void { main_name = std::move(input); }

  auto get_main_script_relative_path() -> std::string { return main_path; }

  auto set_main_script_relative_path(std::string input) -> void { main_path = std::move(input); }

  auto get_start_score() -> std::int64_t { return start_score; }

  auto set_start_score(std::int64_t input) -> void { start_score = input; }

  auto get_last_score() -> std::int64_t { return last_score; }

  auto set_last_score(std::int64_t input) -> void { last_score = input; }

  auto get_graze() -> std::int64_t { return graze; }

  auto set_graze(std::int64_t input) -> void { graze = input; }

  auto get_point() -> std::int64_t { return point; }

  auto set_point(std::int64_t input) -> void { point = input; }

  auto get_end_frame() -> std::uint32_t { return end_frame; }

  auto set_end_frame(std::uint32_t input) -> void { end_frame = input; }

  auto get_rand_seed() -> std::uint32_t { return rand_seed; }

  auto set_rand_seed(std::uint32_t input) -> void { rand_seed = input; }

  auto get_frame_per_second(int frame) -> float { return fps_at(frame); }

  auto add_frame_per_second(float frame) -> void { fps.push_back(frame); }

  auto get_frame_per_second_average() -> double;

  [[nodiscard]] auto get_replay_key_record() noexcept -> record::RecordBuffer* { return &record_key_; }

  auto               get_common_data_area_list() -> std::set<std::string>;
  [[nodiscard]] auto get_common_data(std::string const& area) -> std::unique_ptr<runtime::ScriptCommonData>;
  auto               set_common_data(std::string const& area, runtime::ScriptCommonData const* data) -> void;

  auto get_player_script_id() -> std::string { return player_id; }

  auto set_player_script_id(std::string input) -> void { player_id = std::move(input); }

  auto get_player_script_file_name() -> std::string { return player_file; }

  auto set_player_script_file_name(std::string input) -> void { player_file = std::move(input); }

  auto get_player_script_replay_name() -> std::string { return player_replay_name; }

  auto set_player_script_replay_name(std::string input) -> void { player_replay_name = std::move(input); }

  auto get_player_life() -> double { return player_life; }

  auto set_player_life(double input) -> void { player_life = input; }

  auto get_player_bomb_count() -> double { return player_bombs; }

  auto set_player_bomb_count(double input) -> void { player_bombs = input; }

  auto get_player_power() -> double { return player_power; }

  auto set_player_power(double input) -> void { player_power = input; }

  auto get_player_rebirth_frame() -> int { return rebirth_frame; }

  auto set_player_rebirth_frame(int input) -> void { rebirth_frame = input; }

 private:
  std::map<std::string, runtime::ScriptCommonData> areas_;
  record::RecordBuffer                             record_key_;
};

class ReplayInformationManager {
 public:
  ReplayInformationManager() = default;

  auto               update_information_list(std::string const& path_script) -> void;
  auto               get_index_list() -> std::vector<int>;
  [[nodiscard]] auto get_information(int index) const -> ReplayInformation*;
  [[nodiscard]] auto take_information(int index) -> std::unique_ptr<ReplayInformation>;

 protected:
  std::map<int, std::unique_ptr<ReplayInformation>> map_info_;
};
}  // namespace engine::stg

// --- merged from engine/stg/library.cppm ---

export namespace engine::stg {
class Paths: public utility::PathProperty {
 public:
  [[nodiscard]] static auto get_system_resource_directory() -> std::string;
  [[nodiscard]] static auto get_system_image_directory() -> std::string;
  [[nodiscard]] static auto get_system_bgm_directory() -> std::string;
  [[nodiscard]] static auto get_system_se_directory() -> std::string;

  [[nodiscard]] static auto get_stg_script_root_directory() -> std::string;
  [[nodiscard]] static auto get_stg_default_script_directory() -> std::string;
  [[nodiscard]] static auto get_player_script_root_directory() -> std::string;

  [[nodiscard]] static auto get_replay_save_directory(std::string const& script_path) -> std::string;
  [[nodiscard]] static auto get_common_data_path(std::string const& script_path, std::string_view area) -> std::string;

  [[nodiscard]] static auto extend_relative_to_full(std::string_view dir, std::string path) -> std::string;
};

class ScriptInformation {
  ScriptMetadata data_;
  // Immutable scan results cross from the menu worker to the frame thread.
  // The final menu list or active scene releases the metadata.
  using Info = std::shared_ptr<ScriptInformation const>;
  using List = std::vector<Info>;
  static auto adapt(std::vector<ScriptMetadata> scripts) -> List;

 public:
  static constexpr int              TYPE_UNKNOWN = std::to_underlying(ScriptType::unknown);
  static constexpr int              TYPE_PLAYER  = std::to_underlying(ScriptType::player);
  static constexpr int              TYPE_SINGLE  = std::to_underlying(ScriptType::single);
  static constexpr int              TYPE_PLURAL  = std::to_underlying(ScriptType::plural);
  static constexpr int              TYPE_STAGE   = std::to_underlying(ScriptType::stage);
  static constexpr int              TYPE_PACKAGE = std::to_underlying(ScriptType::package);
  static constexpr int              MAX_ID       = 8;
  static constexpr std::string_view DEFAULT      = "DEFAULT";

  explicit ScriptInformation(ScriptMetadata data): data_(std::move(data)) {}

  [[nodiscard]] auto type_code() const noexcept -> int { return std::to_underlying(data_.type); }

  [[nodiscard]] auto get_script_path() const noexcept -> std::string const& { return data_.path; }

  [[nodiscard]] auto get_archive_path() const -> std::string { return data_.archive; }

  [[nodiscard]] auto id_value() const -> std::string { return data_.id; }

  [[nodiscard]] auto get_title() const -> std::string { return data_.title; }

  [[nodiscard]] auto get_text() const -> std::string { return data_.text; }

  [[nodiscard]] auto get_image_path() const -> std::string { return data_.image; }

  [[nodiscard]] auto get_system_path() const -> std::string { return data_.system; }

  [[nodiscard]] auto get_background_path() const -> std::string { return data_.background; }

  [[nodiscard]] auto get_bgm_path() const -> std::string { return data_.bgm; }

  [[nodiscard]] auto get_replay_name() const -> std::string { return data_.replay_name; }

  [[nodiscard]] auto get_player_list() const noexcept -> std::vector<std::string> const& { return data_.players; }

  [[nodiscard]] static auto create_script_information(
    runtime::ClientServices const& host,
    std::string const&             path,
    bool                           need  = true,
    std::string*                   error = nullptr
  ) -> Info;
  [[nodiscard]] static auto create_script_information(
    std::string const& path,
    std::string_view   archive,
    std::string const& bytes,
    bool               need     = true,
    std::string*       error    = nullptr,
    bool               extended = false
  ) -> Info;
  [[nodiscard]] auto create_player_script_information_list(runtime::ClientServices const& host) const -> List;
  [[nodiscard]] static auto
  create_script_information_list(std::string const& path, bool need = true, bool extended = false) -> List;
  [[nodiscard]] static auto find_player_script_information_list(std::string const& root, bool extended = false) -> List;
  static auto               sort_player_list(List& list) -> void;
  [[nodiscard]] static auto is_exclude_extension(std::string_view extension, bool extended = false) -> bool;
};
}  // namespace engine::stg

// --- merged from engine/stg/information.cppm ---

export namespace engine::stg {
struct Information {};
template<class T>
concept information_type = std::derived_from<T, Information>;

class ControlScriptInformation: public Information {
  std::vector<std::shared_ptr<ScriptInformation const>> players_;
  ReplayInformationManager                              replays_;

 public:
  auto load_free_player_list(bool extended) -> void {
    players_ =
      ScriptInformation::find_player_script_information_list(Paths::get_player_script_root_directory(), extended);
    ScriptInformation::sort_player_list(players_);
  }

  [[nodiscard]] auto& get_free_player_list() noexcept { return players_; }

  auto load_replay_information(std::string const& main_path) -> void { replays_.update_information_list(main_path); }

  [[nodiscard]] auto get_replay_information_manager() noexcept -> ReplayInformationManager* { return &replays_; }

  [[nodiscard]] auto get_replay_information_manager() const noexcept -> ReplayInformationManager const* {
    return &replays_;
  }
};

class PlayerInformation: public Information, public PlayerStats {
 public:
  [[nodiscard]] auto get_life() const noexcept -> double { return life; }

  auto set_life(double input) noexcept -> void { this->life = input; }

  [[nodiscard]] auto get_spell() const noexcept -> double { return spell; }

  auto set_spell(double input) noexcept -> void { this->spell = input; }

  [[nodiscard]] auto get_power() const noexcept -> double { return power; }

  auto set_power(double input) noexcept -> void { this->power = input; }

  [[nodiscard]] auto get_rebirth_frame() const noexcept -> int { return rebirth_frame; }

  auto set_rebirth_frame(int frame) noexcept -> void { rebirth_frame = frame; }
};

class SystemInformation: public Information, public SystemState {
 public:
  static constexpr int SCENE_NULL            = std::to_underlying(Scene::idle);
  static constexpr int SCENE_PACKAGE_CONTROL = std::to_underlying(Scene::package);
  static constexpr int SCENE_STG             = std::to_underlying(Scene::stage);
  static constexpr int SCENE_REPLAY_SAVE     = std::to_underlying(Scene::save);
  static constexpr int SCENE_END             = std::to_underlying(Scene::end);

 public:
  SystemInformation(): SystemState(Paths::get_stg_default_script_directory()) {}

  auto is_package_mode() const noexcept -> bool {
    return info_main_ && info_main_->type_code() == ScriptInformation::TYPE_PACKAGE;
  }

  auto clear_retry_flag() -> void { reset_retry(); }

  [[nodiscard]] auto get_scene() const noexcept -> int { return std::to_underlying(this->scene); }

  auto set_scene(int input) noexcept -> void { this->scene = static_cast<Scene>(input); }

  [[nodiscard]] auto is_stg_end() const noexcept -> bool { return this->ended; }

  auto set_stg_end() noexcept -> void { this->ended = true; }

  [[nodiscard]] auto is_retry() const noexcept -> bool { return this->retry; }

  auto set_retry() noexcept -> void { this->retry = true; }

  [[nodiscard]] auto is_error() const noexcept -> bool { return errors.pending(); }

  auto record_error(std::string error) -> void { errors.push(std::move(error)); }

  [[nodiscard]] auto error_message_text() const -> std::string { return errors.text(); }

  [[nodiscard]] auto get_pause_script_path() const noexcept -> std::string const& { return this->pause_path; }

  auto set_pause_script_path(std::string path) -> void { this->pause_path = std::move(path); }

  [[nodiscard]] auto get_end_scene_script_path() const noexcept -> std::string const& { return this->end_path; }

  auto set_end_scene_script_path(std::string path) -> void { this->end_path = std::move(path); }

  [[nodiscard]] auto get_replay_save_scene_script_path() const noexcept -> std::string const& {
    return this->save_path;
  }

  auto set_replay_save_scene_script_path(std::string path) -> void { this->save_path = std::move(path); }

  [[nodiscard]] auto get_main_script_information() const noexcept -> std::shared_ptr<ScriptInformation const> const& {
    return info_main_;
  }

  auto set_main_script_information(std::shared_ptr<ScriptInformation const> info) -> void {
    info_main_ = std::move(info);
  }

  [[nodiscard]] auto get_active_replay_information() const noexcept -> ReplayInformation* {
    return info_replay_active_.get();
  }

  auto set_active_replay_information(std::unique_ptr<ReplayInformation> info) -> void {
    info_replay_active_ = std::move(info);
  }

  auto set_invalid_render_priority(int lower, int upper) noexcept -> void { invalid = {lower, upper}; }

  [[nodiscard]] auto get_invalid_render_priority_min() const noexcept -> int { return this->invalid.first; }

  [[nodiscard]] auto get_invalid_render_priority_max() const noexcept -> int { return this->invalid.last; }

  auto add_replay_target_key(int id) -> void { this->keys.insert(id); }

  [[nodiscard]] auto get_replay_target_key_list() const noexcept -> std::set<int> const& { return this->keys; }

 private:
  std::shared_ptr<ScriptInformation const> info_main_;
  std::unique_ptr<ReplayInformation>       info_replay_active_;
};

inline auto stage_rng(script::RngMode mode, std::optional<script::RngMode> requested, bool replay) -> script::RngMode {
  return !replay || mode == script::RngMode::ph3sx_xoshiro256ss ? mode : requested.value_or(mode);
}

template<class Rectangle>
class StageInformation: public Information, public StageState {
 public:
  explicit StageInformation(runtime::ClientServices const& services = {}):
    rand_(std::make_unique<runtime::ScriptRandom>(services.seed, services.observe)) {
    if (services.dialect && services.dialect->semantics.typed_int64) items = 40;
  }

  static auto accumulate(std::int64_t& total, std::int64_t increment) noexcept -> void {
    total = std::bit_cast<std::int64_t>(static_cast<std::uint64_t>(total) + static_cast<std::uint64_t>(increment));
  }

  static constexpr int RESULT_UNKNOWN     = std::to_underlying(Result::unknown);
  static constexpr int RESULT_BREAK_OFF   = std::to_underlying(Result::aborted);
  static constexpr int RESULT_PLAYER_DOWN = std::to_underlying(Result::down);
  static constexpr int RESULT_CLEARED     = std::to_underlying(Result::cleared);

  [[nodiscard]] auto is_end() -> bool { return this->ended; }

  auto set_end() -> void { this->ended = true; }

  [[nodiscard]] auto is_pause() -> bool { return this->paused; }

  auto set_pause(bool value) -> void { this->paused = value; }

  [[nodiscard]] auto is_replay() -> bool { return this->replay; }

  auto set_replay(bool replaying) -> void { this->replay = replaying; }

  [[nodiscard]] auto get_current_frame() -> int { return this->frame; }

  auto advance_frame() -> void { advance(); }

  [[nodiscard]] auto get_stage_index() -> int { return this->index; }

  auto set_stage_index(int input) -> void { this->index = input; }

  [[nodiscard]] auto get_main_script_information() -> std::shared_ptr<ScriptInformation const> {
    return info_main_script_;
  }

  auto set_main_script_information(std::shared_ptr<ScriptInformation const> info) -> void {
    info_main_script_ = std::move(info);
  }

  [[nodiscard]] auto get_player_script_information() -> std::shared_ptr<ScriptInformation const> {
    return info_player_script_;
  }

  auto set_player_script_information(std::shared_ptr<ScriptInformation const> info) -> void {
    info_player_script_ = std::move(info);
  }

  [[nodiscard]] auto get_player_object_information() -> std::shared_ptr<PlayerInformation> {
    return info_player_object_;
  }

  auto set_player_object_information(std::shared_ptr<PlayerInformation> info) -> void {
    info_player_object_ = std::move(info);
  }

  [[nodiscard]] auto get_replay_data() -> std::shared_ptr<ReplayInformation::StageData> { return replay_stage_data_; }

  auto set_replay_data(std::shared_ptr<ReplayInformation::StageData> data) -> void {
    replay_stage_data_ = std::move(data);
  }

  [[nodiscard]] auto get_stg_frame_rect() -> Rectangle {
    auto const& area = this->rect;
    return {area.left, area.top, area.right, area.bottom};
  }

  [[nodiscard]] auto get_stg_frame_min_priority() -> int { return this->lower; }

  auto set_stg_frame_min_priority(int pri) -> void { this->lower = pri; }

  [[nodiscard]] auto get_stg_frame_max_priority() -> int { return this->upper; }

  auto set_stg_frame_max_priority(int pri) -> void { this->upper = pri; }

  [[nodiscard]] auto get_shot_object_priority() -> int { return this->shots; }

  auto set_shot_object_priority(int pri) -> void { this->shots = pri; }

  [[nodiscard]] auto get_item_object_priority() -> int { return this->items; }

  auto set_item_object_priority(int pri) -> void { this->items = pri; }

  [[nodiscard]] auto get_camera_focus_permit_priority() -> int { return this->camera; }

  auto set_camera_focus_permit_priority(int pri) -> void { this->camera = pri; }

  [[nodiscard]] auto get_shot_auto_delete_clip() -> Rectangle {
    auto const& area = this->clip;
    return {area.left, area.top, area.right, area.bottom};
  }

  auto set_shot_auto_delete_clip(Rectangle input) -> void {
    this->clip = {
      static_cast<int>(input.left),
      static_cast<int>(input.top),
      static_cast<int>(input.right),
      static_cast<int>(input.bottom)
    };
  }

  [[nodiscard]] auto get_mersenne_twister() -> std::shared_ptr<runtime::ScriptRandom> { return rand_; }

  auto set_mersenne_twister_seed(int seed) -> void {
    if (rand_) rand_->initialize_state(static_cast<std::uint32_t>(seed));
  }

  [[nodiscard]] auto get_score() -> std::int64_t { return this->score; }

  auto set_score(std::int64_t input) -> void { this->score = input; }

  auto add_score(std::int64_t inc) -> void { accumulate(this->score, inc); }

  [[nodiscard]] auto get_graze() -> std::int64_t { return this->graze; }

  auto set_graze(std::int64_t input) -> void { this->graze = input; }

  auto add_graze(std::int64_t inc) -> void { accumulate(this->graze, inc); }

  [[nodiscard]] auto get_point() -> std::int64_t { return this->point; }

  auto set_point(std::int64_t input) -> void { this->point = input; }

  auto increase_points(std::int64_t inc) -> void { accumulate(this->point, inc); }

  [[nodiscard]] auto get_result() -> int { return std::to_underlying(this->result); }

  auto set_result(int input) -> void { this->result = static_cast<Result>(input); }

  [[nodiscard]] auto get_stage_start_time() -> std::int64_t { return this->start_time; }

  auto set_stage_start_time(std::int64_t time) -> void { this->start_time = time; }

 protected:
  std::shared_ptr<ScriptInformation const>      info_main_script_;
  std::shared_ptr<ScriptInformation const>      info_player_script_;
  std::shared_ptr<PlayerInformation>            info_player_object_;
  std::shared_ptr<ReplayInformation::StageData> replay_stage_data_;

  std::shared_ptr<runtime::ScriptRandom> rand_;
};

template<class Stage>
class StageStartData:
  public Information,
  public StageStart<
    std::shared_ptr<Stage>,
    std::shared_ptr<ReplayInformation::StageData>,
    std::shared_ptr<PlayerInformation>> {
 public:
  [[nodiscard]] auto get_stage_information() -> std::shared_ptr<Stage> { return this->stage; }

  auto set_stage_information(std::shared_ptr<Stage> info) -> void { this->stage = std::move(info); }

  [[nodiscard]] auto get_stage_replay_data() -> std::shared_ptr<ReplayInformation::StageData> { return this->replay; }

  auto set_stage_replay_data(std::shared_ptr<ReplayInformation::StageData> data) -> void {
    this->replay = std::move(data);
  }

  [[nodiscard]] auto get_prev_stage_information() -> std::shared_ptr<Stage> { return this->previous; }

  auto set_prev_stage_information(std::shared_ptr<Stage> info) -> void { this->previous = std::move(info); }

  [[nodiscard]] auto get_prev_player_information() -> std::shared_ptr<PlayerInformation> { return this->player; }

  auto set_prev_player_information(std::shared_ptr<PlayerInformation> info) -> void { this->player = std::move(info); }
};

template<class Stage>
class PackageInformation:
  public Information,
  public PackageState<
    std::shared_ptr<StageStartData<Stage>>,
    std::unique_ptr<ReplayInformation>,
    std::shared_ptr<ScriptInformation const>> {
 public:
  [[nodiscard]] auto is_end() -> bool { return this->ended; }

  auto set_end() -> void { this->ended = true; }

 private:
  static auto fresh_stage() -> std::shared_ptr<StageStartData<Stage>> {
    auto next_stage = std::make_unique<StageStartData<Stage>>();
    next_stage->set_stage_information(std::make_unique<Stage>());
    return next_stage;
  }

 public:
  auto initialize_stage_data() -> void { this->initialize(fresh_stage()); }

  auto finish_current_stage() -> void { finish_package_stage(*this, fresh_stage); }

  auto get_next_stage_data() -> std::shared_ptr<StageStartData<Stage>> { return this->next; }

  auto set_next_stage_data(std::shared_ptr<StageStartData<Stage>> data) -> void { this->next = std::move(data); }

  auto get_stage_data_list() -> std::vector<std::shared_ptr<StageStartData<Stage>>>& { return this->stages; }

  [[nodiscard]] auto get_replay_information() const noexcept -> ReplayInformation* { return this->replay.get(); }

  auto set_replay_information(std::unique_ptr<ReplayInformation> info) -> void { this->replay = std::move(info); }

  [[nodiscard]] auto get_main_script_information() -> std::shared_ptr<ScriptInformation const> { return this->script; }

  auto set_main_script_information(std::shared_ptr<ScriptInformation const> info) -> void {
    this->script = std::move(info);
  }

  [[nodiscard]] auto get_package_start_time() -> std::int64_t { return this->start_time; }

  auto set_package_start_time(std::int64_t time) -> void { this->start_time = time; }
};
}  // namespace engine::stg

// --- merged from engine/stg/system.cppm ---

export namespace engine::stg {
template<class Input>
class ReplayKeys {
  input::KeyReplayManager replay_;
  Input*                  input_{};
  bool                    playing_{};

 public:
  static constexpr int STATE_RECORD = 0;
  static constexpr int STATE_REPLAY = 1;

  explicit ReplayKeys(Input* device): input_(device) {}

  auto set_manage_state(int mode) noexcept -> void { playing_ = mode == STATE_REPLAY; }

  auto add_target(int key) -> void { replay_.add(key); }

  [[nodiscard]] auto peek(int id) const noexcept -> std::optional<int> {
    return playing_ ? replay_.peek(id) : std::nullopt;
  }

  auto update_state_for_frame() -> void {
    if (!input_) return;
    replay_.update(playing_, [&](int id) { return input_->get_virtual_key_state(id); }, [&](int id, int state) {
      if (auto key = input_->get_virtual_key(id); key != nullptr) key->set_key_state(state);
    });
  }

  [[nodiscard]] auto is_target_key_code(int code) const -> bool {
    return input_ && ranges::any_of(replay_.targets(), [&](int id) {
      auto key = input_->get_virtual_key(id);
      return key != nullptr && key->get_key_code() == code;
    });
  }

  [[nodiscard]] auto read_record(record::RecordBuffer const& source) -> bool { return replay_.read(source); }

  auto write_record(record::RecordBuffer& target) const -> void {
    if (!replay_.write(target)) target.clear_contents();
  }
};

// Controllers are pinned while invoking scripts. A callback can replace a scene synchronously.
template<class Host, class Stage, class Package, class End, class Save, class Info>
class SystemController {
  using StartData = StageStartData<Info>;

  auto host() noexcept -> Host& { return static_cast<Host&>(*this); }

 protected:
  std::unique_ptr<SystemInformation>                info_system_;
  std::shared_ptr<runtime::ScriptEngineCache>       script_engine_cache_;
  std::shared_ptr<runtime::ScriptCommonDataManager> common_data_manager_;
  std::shared_ptr<End>                              end_scene_;
  std::shared_ptr<Save>                             replay_save_scene_;
  std::shared_ptr<Stage>                            stage_controller_;
  std::shared_ptr<Package>                          package_controller_;
  std::unique_ptr<ControlScriptInformation>         info_control_script_;

 public:
  engine::presentation::GameMode         game_mode{engine::presentation::GameMode::automatic};
  std::optional<engine::script::RngMode> replay_rng{};
  int                                    live_stage_seed{};

  auto initialize_state(std::unique_ptr<SystemInformation> system) -> void {
    info_system_         = std::move(system);
    common_data_manager_ = std::make_unique<runtime::ScriptCommonDataManager>(runtime::client_thread_id());
    script_engine_cache_ = std::make_unique<runtime::ScriptEngineCache>();
    info_control_script_ = std::make_unique<ControlScriptInformation>();
  }

  [[nodiscard]] auto get_system_information() const noexcept -> SystemInformation* { return info_system_.get(); }

  [[nodiscard]] auto stage_owner() const noexcept { return stage_controller_; }

  [[nodiscard]] auto get_stage_controller() const noexcept -> Stage* { return stage_controller_.get(); }

  [[nodiscard]] auto get_package_controller() const noexcept -> Package* { return package_controller_.get(); }

  [[nodiscard]] auto get_control_script_information() const noexcept -> ControlScriptInformation* {
    return info_control_script_.get();
  }

  [[nodiscard]] auto get_script_engine_cache() const { return script_engine_cache_; }

  [[nodiscard]] auto get_common_data_manager() const { return common_data_manager_; }

  auto launch_scene(std::shared_ptr<ScriptInformation const> player, ReplayInformation* replay, auto mount) -> void {
    auto* system = get_system_information();
    if (!system) return;
    auto main = system->get_main_script_information();
    if (!main) return system->record_error("missing main script");
    if (!main->get_archive_path().empty()) mount(main->get_archive_path());
    if (player && !player->get_archive_path().empty()) mount(player->get_archive_path());
    system->start(system->is_package_mode(), [&](Scene target) {
      if (target == Scene::package) {
        std::shared_ptr<Package> next = std::make_unique<Package>(&host());
        package_controller_           = next;
        next->initialize_state();
        return;
      }
      std::shared_ptr<ReplayInformation::StageData> record;
      if (replay) {
        record = replay->get_stage_data(0);
        if (!record) return system->record_error("invalid replay stage index");
      }
      auto stage = std::make_unique<Info>();
      stage->set_main_script_information(main);
      stage->set_player_script_information(player);
      start_stg_scene(std::move(stage), record);
    });
  }

  auto retry() -> void {
    auto                       package = package_controller_ ? package_controller_->get_package_information() : nullptr;
    std::shared_ptr<StartData> start   = std::make_unique<StartData>();
    start->set_stage_information(std::make_unique<Info>());
    if (!info_system_) return;
    bool const ready = package && retry_package(*package, start);
    info_system_->clear_retry_flag();
    if (!ready) return info_system_->record_error("missing retry stage");
    host().start_stg_scene(start);
  }

  auto control(auto ended) -> void {
    if (info_system_)
      control_scene(*info_system_, package_controller_, stage_controller_, end_scene_, replay_save_scene_, [&] {
        trans_stg_end_scene();
      }, ended);
  }

  auto render_scenes(auto objects) -> void {
    if (!info_system_ || info_system_->is_error()) return;
    info_system_->render([&](SystemStep op) {
      if (op == SystemStep::objects) objects();
      if (op == SystemStep::render_end)
        if (auto scene = end_scene_) scene->render_frame();
      if (op == SystemStep::render_save)
        if (auto scene = replay_save_scene_) scene->render_frame();
    });
  }

  auto start_stg_scene(std::shared_ptr<Info> stage, std::shared_ptr<ReplayInformation::StageData> replay) -> void {
    auto next = std::make_unique<StartData>();
    next->set_stage_information(std::move(stage));
    next->set_stage_replay_data(std::move(replay));
    host().start_stg_scene(std::move(next));
  }

  auto enter(std::shared_ptr<StartData> const& data) -> void {
    if (!info_system_) return;
    if (!data || !data->get_stage_information()) return info_system_->record_error("missing stage data");
    info_system_->enter_stage([&] {
      std::shared_ptr<Stage> next = std::make_unique<Stage>(&host());
      stage_controller_           = next;
      next->initialize_state(data);
    });
  }

  auto trans_stg_end_scene() -> void {
    if (!info_system_) return;
    auto stage = stage_controller_ ? stage_controller_->get_stage_information() : nullptr;
    info_system_->enter_end(stage && stage->is_replay(), [&] {
      auto replay = host().create_replay_information();
      if (!replay) return false;
      info_system_->set_active_replay_information(std::move(replay));
      std::shared_ptr<End> next = std::make_unique<End>(&host());
      end_scene_                = next;
      next->start_scene();
      return true;
    });
  }

  auto trans_replay_save_scene() -> void {
    if (!info_system_) return;
    info_system_->enter_save([&] {
      std::shared_ptr<Save> next = std::make_unique<Save>(&host());
      replay_save_scene_         = next;
      next->start_scene();
    });
  }

  [[nodiscard]] auto record_replay(auto now) -> std::unique_ptr<ReplayInformation> {
    if (!info_system_) return {};
    auto res = std::make_unique<ReplayInformation>();

    if (stage_controller_ == nullptr) {
      info_system_->record_error("no stage to record");
      return {};
    }
    std::shared_ptr<Info> info_last_stage = stage_controller_->get_stage_information();
    if (
      info_last_stage == nullptr
      || info_last_stage->get_player_script_information() == nullptr
      || info_last_stage->get_replay_data() == nullptr
    ) {
      info_system_->record_error("incomplete replay stage");
      return {};
    }
    auto         player = info_last_stage->get_player_script_information();
    ActiveReplay active;
    active.header.player_file        = utility::PathProperty::get_file_name(player->get_script_path());
    active.header.player_id          = player->id_value();
    active.header.player_replay_name = player->get_replay_name();
    if (info_system_->is_package_mode()) {
      auto package = package_controller_ ? package_controller_->get_package_information() : nullptr;
      if (!package) {
        info_system_->record_error("missing replay package");
        return {};
      }
      for (auto const& start: package->get_stage_data_list()) {
        if (!start) {
          info_system_->record_error("missing replay stage");
          return {};
        }
        auto const stage = start->get_stage_information();
        auto       data  = stage ? stage->get_replay_data() : nullptr;
        if (!data) {
          info_system_->record_error("incomplete replay stage");
          return {};
        }
        active.append(*data);
        res->set_stage_data(stage->get_stage_index(), std::move(data));
      }
    } else {
      res->set_stage_data(0, info_last_stage->get_replay_data());
      active.append(*info_last_stage->get_replay_data());
    }

    static_cast<ReplayHeader&>(*res) = active.finish(info_last_stage->get_score(), now());
    return res;
  }

  auto terminate_script_all() -> void {
    terminate_all([&](ScriptGroup group, std::string const& reason) {
      auto stop = [&](auto manager) {
        if (manager != nullptr) manager->terminate_script_all(reason);
      };
      switch (group) {
      case ScriptGroup::package:
        if (package_controller_) stop(package_controller_->get_script_manager());
        break;
      case ScriptGroup::stage:
        if (auto current = stage_controller_) stop(current->get_script_manager_p());
        break;
      case ScriptGroup::pause:
        if (stage_controller_)
          if (auto pause = stage_controller_->get_pause_manager(); pause != nullptr) stop(pause->get_script_manager());
        break;
      case ScriptGroup::end:
        if (end_scene_) stop(end_scene_->get_script_manager());
        break;
      case ScriptGroup::save:
        if (replay_save_scene_) stop(replay_save_scene_->get_script_manager());
        break;
      }
    });
  }
};

template<class System, class Manager, class Information>
class PackageController {
  System*                      system_{};
  std::unique_ptr<Information> info_;
  std::shared_ptr<Manager>     manager_;

 public:
  explicit PackageController(System* system) noexcept: system_(system) {}

  [[nodiscard]] auto get_system_controller() const noexcept { return system_; }

  [[nodiscard]] auto get_package_information() const noexcept -> Information* { return info_.get(); }

  [[nodiscard]] auto get_script_manager() const noexcept { return manager_; }

  [[nodiscard]] auto get_main_object_manager() const {
    using Objects = decltype(manager_->get_object_manager());
    return manager_ ? manager_->get_object_manager() : Objects{};
  }

  auto initialize(int role, auto log, auto clock) -> void {
    if (!system_) return;
    auto system = system_->get_system_information();
    if (!system) return;
    auto main = system->get_main_script_information();
    if (!main) return system->record_error("missing package script");
    info_        = std::make_unique<Information>();
    manager_     = std::make_unique<Manager>(system_);
    auto current = manager_;
    info_->set_main_script_information(main);
    auto path = main->get_script_path();
    log(path);
    if (!launch(current, {path, role})) return system->record_error(script::from_script_text(current->load_error()));
    if (current == manager_) info_->set_package_start_time(clock());
  }

  auto run_frame_step() -> void {
    auto current = manager_;
    if (!current) return;
    package_work([&] { current->run_frame_step(); }, [&] {
      return current == manager_ && current->has_closing_scripts();
    });
  }

  auto render_frame() const noexcept -> void {}
};

template<class System, class Manager, auto stage_event>
class ExtensionController {
  using Step = ExtensionStep;
  System*                  system_{};
  Extension                kind_{};
  std::shared_ptr<Manager> manager_;
  std::uint64_t            epoch_{};

  auto release(Step op, auto const& stage) -> void {
    if (op == Step::finalize) finish_extension(manager_);
    if (op == Step::leave && stage)
      if (auto scripts = stage->get_script_manager_r(); scripts != nullptr)
        scripts->request_event_all(stage_event(pause_leave));
  }

 public:
  static constexpr int pause_enter = 16;
  static constexpr int pause_leave = 17;

  explicit ExtensionController(System* system, Extension kind) noexcept: system_(system), kind_(kind) {}

  [[nodiscard]] auto get_script_manager() const noexcept { return manager_; }

  auto start_scene() -> void {
    if (!system_) return;
    auto info = system_->get_system_information();
    if (!info) return;
    auto       stage = system_->stage_owner();
    auto       state = stage ? stage->get_stage_information() : nullptr;
    auto const token = ++epoch_;
    info->start_extension(kind_, state.get(), [&](Step op) {
      if (token != epoch_) return;
      switch (op) {
      case Step::enter:
        if (stage)
          if (auto scripts = stage->get_script_manager_r(); scripts != nullptr)
            scripts->request_event_all(stage_event(pause_enter));
        break;
      case Step::manager: {
        manager_.reset();
        if (token != epoch_) return;
        std::shared_ptr<Manager> current = std::make_unique<Manager>(system_);
        if (token != epoch_) return;
        manager_ = current;
        if (stage) Manager::add_relative_script_manager_mutual(current, stage->get_script_manager_r());
        if (auto package = system_->get_package_controller())
          Manager::add_relative_script_manager_mutual(current, package->get_script_manager());
        break;
      }
      case Step::transition:
        if (stage) stage->render_to_transition_texture();
        break;
      case Step::script: {
        auto const& path = kind_ == Extension::pause ? info->pause_path
                         : kind_ == Extension::end   ? info->end_path
                                                     : info->save_path;
        if (auto current = manager_; current && !launch(current, {path, static_cast<int>(kind_)}))
          info->record_error(script::from_script_text(current->load_error()));
        break;
      }
      default: break;
      }
    }, stage_event(pause_enter) != pause_enter);
  }

  auto tick(auto reset) -> void {
    auto current = manager_;
    if (!current || !system_) return;
    auto const token = epoch_;
    current->run_frame_step();
    if (token != epoch_ || current != manager_) return;
    auto value = current->get_result_value();
    if (!current->is_real_value(value) && !value.is_integer()) return;
    auto info = system_->get_system_information();
    if (!info) return;
    auto stage = system_->stage_owner();
    auto state = stage ? stage->get_stage_information() : nullptr;
    info->resolve_extension(
      kind_,
      state.get(),
      info->is_package_mode(),
      value.is_integer() ? static_cast<double>(value.as_int()) : value.as_real(),
      [&](Step op) {
      if (token != epoch_) return;
      if (op == Step::go_end) system_->trans_stg_end_scene();
      else if (op == Step::go_save) system_->trans_replay_save_scene();
      else if (op == Step::reset_input) reset();
      else release(op, stage);
    }
    );
  }

  auto render_frame() -> void {
    if (auto current = manager_) current->render_frame();
  }

  auto finish_sequence() -> void {
    if (!system_) return;
    auto info = system_->get_system_information();
    if (!info) return;
    auto       stage = system_->stage_owner();
    auto       state = stage ? stage->get_stage_information() : nullptr;
    auto const token = ++epoch_;
    info->finish_extension(kind_, state.get(), manager_ != nullptr, [&](Step op) {
      if (token == epoch_) release(op, stage);
    });
  }
};
}  // namespace engine::stg
