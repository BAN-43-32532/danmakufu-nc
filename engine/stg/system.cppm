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
  std::shared_ptr<runtime::ScriptCommonData> user_data_;
  std::map<int, std::shared_ptr<StageData>>  map_stage_data_;

 public:
  ReplayInformation();

  std::string get_path() { return path; }

  std::string get_player_script_id() { return player_id; }

  void set_player_script_id(std::string input) { player_id = std::move(input); }

  std::string get_player_script_file_name() { return player_file; }

  void set_player_script_file_name(std::string input) { player_file = std::move(input); }

  std::string get_player_script_replay_name() { return player_replay_name; }

  void set_player_script_replay_name(std::string input) { player_replay_name = std::move(input); }

  std::string get_comment() { return comment; }

  void set_comment(std::string text) { comment = std::move(text); }

  std::string get_user_name() { return user_name; }

  void set_user_name(std::string input) { user_name = std::move(input); }

  std::int64_t get_total_score() { return total_score; }

  void set_total_score(std::int64_t input) { total_score = input; }

  double get_average_fps() { return average_fps; }

  void set_average_fps(double input) { average_fps = input; }

  std::string get_date_as_string();

  void                set_user_data(std::string const& key, script::ScriptValue const& val);
  script::ScriptValue get_user_data(std::string const& key);
  bool                is_user_data_exists(std::string const& key);

  std::shared_ptr<StageData> get_stage_data(int stage) {
    auto it = map_stage_data_.find(stage);
    return it == map_stage_data_.end() ? nullptr : it->second;
  }

  void set_stage_data(int stage, std::shared_ptr<StageData> data) { map_stage_data_[stage] = std::move(data); }

  std::vector<int> get_stage_index_list();

  bool save_to_file(std::string const& script_path, int index);
  static std::shared_ptr<ReplayInformation>
  create_from_file(std::string const& script_path, std::string const& source_filename);
  static std::shared_ptr<ReplayInformation> create_from_file(std::string const& path);
};

class ReplayInformation::StageData: public StageReplayData {
 public:
  StageData();
  // Keep snapshots in the VM value domain until the destination format is known.
  bool import_areas(bool typed);
  bool export_areas(StageReplayData& target, bool typed);

  std::string get_main_script_id() { return main_id; }

  void set_main_script_id(std::string input) { main_id = std::move(input); }

  std::string get_main_script_name() { return main_name; }

  void set_main_script_name(std::string input) { main_name = std::move(input); }

  std::string get_main_script_relative_path() { return main_path; }

  void set_main_script_relative_path(std::string input) { main_path = std::move(input); }

  std::int64_t get_start_score() { return start_score; }

  void set_start_score(std::int64_t input) { start_score = input; }

  std::int64_t get_last_score() { return last_score; }

  void set_last_score(std::int64_t input) { last_score = input; }

  std::int64_t get_graze() { return graze; }

  void set_graze(std::int64_t input) { graze = input; }

  std::int64_t get_point() { return point; }

  void set_point(std::int64_t input) { point = input; }

  auto get_end_frame() -> std::uint32_t { return end_frame; }

  void set_end_frame(std::uint32_t input) { end_frame = input; }

  auto get_rand_seed() -> std::uint32_t { return rand_seed; }

  void set_rand_seed(std::uint32_t input) { rand_seed = input; }

  float get_frame_per_second(int frame) { return fps_at(frame); }

  void add_frame_per_second(float frame) { fps.push_back(frame); }

  double get_frame_per_second_average();

  std::shared_ptr<record::RecordBuffer> get_replay_key_record() { return record_key_; }

  void set_replay_key_record(std::shared_ptr<record::RecordBuffer> rec) { record_key_ = std::move(rec); }

  std::set<std::string>                      get_common_data_area_list();
  std::shared_ptr<runtime::ScriptCommonData> get_common_data(std::string const& area);
  void set_common_data(std::string const& area, std::shared_ptr<runtime::ScriptCommonData> const& shared_area);

  std::string get_player_script_id() { return player_id; }

  void set_player_script_id(std::string input) { player_id = std::move(input); }

  std::string get_player_script_file_name() { return player_file; }

  void set_player_script_file_name(std::string input) { player_file = std::move(input); }

  std::string get_player_script_replay_name() { return player_replay_name; }

  void set_player_script_replay_name(std::string input) { player_replay_name = std::move(input); }

  double get_player_life() { return player_life; }

  void set_player_life(double input) { player_life = input; }

  double get_player_bomb_count() { return player_bombs; }

  void set_player_bomb_count(double input) { player_bombs = input; }

  double get_player_power() { return player_power; }

  void set_player_power(double input) { player_power = input; }

  int get_player_rebirth_frame() { return rebirth_frame; }

  void set_player_rebirth_frame(int input) { rebirth_frame = input; }

 private:
  std::map<std::string, runtime::ScriptCommonData> areas_;
  std::shared_ptr<record::RecordBuffer> record_key_;
};

class ReplayInformationManager {
 public:
  ReplayInformationManager() = default;

  void                               update_information_list(std::string const& path_script);
  std::vector<int>                   get_index_list();
  std::shared_ptr<ReplayInformation> get_information(int index);

 protected:
  std::map<int, std::shared_ptr<ReplayInformation>> map_info_;
};
}  // namespace engine::stg

// --- merged from engine/stg/library.cppm ---

export namespace engine::stg {
class Paths: public utility::PathProperty {
 public:
  [[nodiscard]] static std::string get_system_resource_directory();
  [[nodiscard]] static std::string get_system_image_directory();
  [[nodiscard]] static std::string get_system_bgm_directory();
  [[nodiscard]] static std::string get_system_se_directory();

  [[nodiscard]] static std::string get_stg_script_root_directory();
  [[nodiscard]] static std::string get_stg_default_script_directory();
  [[nodiscard]] static std::string get_player_script_root_directory();

  [[nodiscard]] static std::string get_replay_save_directory(std::string const& script_path);
  [[nodiscard]] static std::string get_common_data_path(std::string const& script_path, std::string_view area);

  [[nodiscard]] static std::string extend_relative_to_full(std::string_view dir, std::string path);
};

class ScriptInformation {
  ScriptMetadata data_;
  using Info = std::shared_ptr<ScriptInformation>;
  using List = std::vector<Info>;
  static auto adapt(std::vector<ScriptMetadata> scripts) -> List;

 public:
  static constexpr int     TYPE_UNKNOWN = std::to_underlying(ScriptType::unknown);
  static constexpr int     TYPE_PLAYER  = std::to_underlying(ScriptType::player);
  static constexpr int     TYPE_SINGLE  = std::to_underlying(ScriptType::single);
  static constexpr int     TYPE_PLURAL  = std::to_underlying(ScriptType::plural);
  static constexpr int     TYPE_STAGE   = std::to_underlying(ScriptType::stage);
  static constexpr int     TYPE_PACKAGE = std::to_underlying(ScriptType::package);
  static constexpr int     MAX_ID       = 8;
  static constexpr std::string_view DEFAULT = "DEFAULT";

  explicit ScriptInformation(ScriptMetadata data): data_(std::move(data)) {}

  [[nodiscard]] int type_code() const noexcept { return std::to_underlying(data_.type); }

  [[nodiscard]] auto get_script_path() const -> std::string { return data_.path; }

  [[nodiscard]] auto get_archive_path() const -> std::string { return data_.archive; }

  [[nodiscard]] auto id_value() const -> std::string { return data_.id; }

  [[nodiscard]] auto get_title() const -> std::string { return data_.title; }

  [[nodiscard]] auto get_text() const -> std::string { return data_.text; }

  [[nodiscard]] auto get_image_path() const -> std::string { return data_.image; }

  [[nodiscard]] auto get_system_path() const -> std::string { return data_.system; }

  [[nodiscard]] auto get_background_path() const -> std::string { return data_.background; }

  [[nodiscard]] auto get_bgm_path() const -> std::string { return data_.bgm; }

  [[nodiscard]] auto get_replay_name() const -> std::string { return data_.replay_name; }

  [[nodiscard]] auto get_player_list() const -> std::vector<std::string> {
    return data_.players;
  }

  [[nodiscard]] static auto create_script_information(
    runtime::ClientServices const& host,
    std::string const&            path,
    bool                           need  = true,
    std::string*                  error = nullptr
  ) -> Info;
  [[nodiscard]] static auto create_script_information(
    std::string const& path,
    std::string_view   archive,
    std::string const&  bytes,
    bool                need  = true,
    std::string*       error = nullptr
  ) -> Info;
  [[nodiscard]] auto        create_player_script_information_list(runtime::ClientServices const& host) const -> List;
  [[nodiscard]] static auto create_script_information_list(std::string const& path, bool need = true) -> List;
  [[nodiscard]] static auto find_player_script_information_list(std::string const& root) -> List;
  static void               sort_player_list(List& list);
  [[nodiscard]] static bool is_exclude_extension(std::string_view extension);
};
}  // namespace engine::stg

// --- merged from engine/stg/information.cppm ---

export namespace engine::stg {
struct Information {};
template<class T>
concept information_type = std::derived_from<T, Information>;

class ControlScriptInformation: public Information {
  std::vector<std::shared_ptr<ScriptInformation>> players_;
  ReplayInformationManager                        replays_;

 public:
  void load_free_player_list() {
    players_ = ScriptInformation::find_player_script_information_list(Paths::get_player_script_root_directory());
    ScriptInformation::sort_player_list(players_);
  }

  [[nodiscard]] auto& get_free_player_list() noexcept { return players_; }

  void load_replay_information(std::string const& main_path) { replays_.update_information_list(main_path); }

  [[nodiscard]] ReplayInformationManager* get_replay_information_manager() noexcept { return &replays_; }

  [[nodiscard]] ReplayInformationManager const* get_replay_information_manager() const noexcept { return &replays_; }
};

class PlayerInformation: public Information, public PlayerStats {
 public:
  [[nodiscard]] double get_life() const noexcept { return life; }

  void set_life(double input) noexcept { this->life = input; }

  [[nodiscard]] double get_spell() const noexcept { return spell; }

  void set_spell(double input) noexcept { this->spell = input; }

  [[nodiscard]] double get_power() const noexcept { return power; }

  void set_power(double input) noexcept { this->power = input; }

  [[nodiscard]] int get_rebirth_frame() const noexcept { return rebirth_frame; }

  void set_rebirth_frame(int frame) noexcept { rebirth_frame = frame; }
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

  bool is_package_mode() const noexcept {
    return info_main_ && info_main_->type_code() == ScriptInformation::TYPE_PACKAGE;
  }

  void clear_retry_flag() { reset_retry(); }

  [[nodiscard]] int get_scene() const noexcept { return std::to_underlying(this->scene); }

  void set_scene(int input) noexcept { this->scene = static_cast<Scene>(input); }

  [[nodiscard]] bool is_stg_end() const noexcept { return this->ended; }

  void set_stg_end() noexcept { this->ended = true; }

  [[nodiscard]] bool is_retry() const noexcept { return this->retry; }

  void set_retry() noexcept { this->retry = true; }

  [[nodiscard]] bool is_error() const noexcept { return errors.pending(); }

  void record_error(std::string error) { errors.push(std::move(error)); }

  [[nodiscard]] std::string error_message_text() const { return errors.text(); }

  [[nodiscard]] std::string const& get_pause_script_path() const noexcept { return this->pause_path; }

  void set_pause_script_path(std::string path) { this->pause_path = std::move(path); }

  [[nodiscard]] std::string const& get_end_scene_script_path() const noexcept { return this->end_path; }

  void set_end_scene_script_path(std::string path) { this->end_path = std::move(path); }

  [[nodiscard]] std::string const& get_replay_save_scene_script_path() const noexcept { return this->save_path; }

  void set_replay_save_scene_script_path(std::string path) { this->save_path = std::move(path); }

  [[nodiscard]] std::shared_ptr<ScriptInformation> const& get_main_script_information() const noexcept {
    return info_main_;
  }

  void set_main_script_information(std::shared_ptr<ScriptInformation> info) { info_main_ = std::move(info); }

  [[nodiscard]] std::shared_ptr<ReplayInformation> const& get_active_replay_information() const noexcept {
    return info_replay_active_;
  }

  void set_active_replay_information(std::shared_ptr<ReplayInformation> info) { info_replay_active_ = std::move(info); }

  void set_invalid_render_priority(int lower, int upper) noexcept { invalid = {lower, upper}; }

  [[nodiscard]] int get_invalid_render_priority_min() const noexcept { return this->invalid.first; }

  [[nodiscard]] int get_invalid_render_priority_max() const noexcept { return this->invalid.last; }

  void add_replay_target_key(int id) { this->keys.insert(id); }

  [[nodiscard]] std::set<int> const& get_replay_target_key_list() const noexcept { return this->keys; }

 private:
  std::shared_ptr<ScriptInformation> info_main_;
  std::shared_ptr<ReplayInformation> info_replay_active_;
};

inline auto stage_rng(script::RngMode mode, std::optional<bool> ph3) -> script::RngMode {
  if (mode == script::RngMode::ph3sx_xoshiro256ss || !ph3) return mode;
  return *ph3 ? script::RngMode::ph3_mt_u32 : script::RngMode::woo_std_uniform;
}

template<class Rectangle>
class StageInformation: public Information, public StageState {
 public:
  explicit StageInformation(runtime::ClientServices const& services = {}):
    rand_(std::make_unique<runtime::ScriptRandom>(services.seed, services.observe)) {
    if (services.dialect && services.dialect->semantics.typed_int64) items = 40;
  }

  static void accumulate(std::int64_t& total, std::int64_t increment) noexcept {
    total = std::bit_cast<std::int64_t>(static_cast<std::uint64_t>(total) + static_cast<std::uint64_t>(increment));
  }

  static constexpr int RESULT_UNKNOWN     = std::to_underlying(Result::unknown);
  static constexpr int RESULT_BREAK_OFF   = std::to_underlying(Result::aborted);
  static constexpr int RESULT_PLAYER_DOWN = std::to_underlying(Result::down);
  static constexpr int RESULT_CLEARED     = std::to_underlying(Result::cleared);

  [[nodiscard]] bool is_end() { return this->ended; }

  void set_end() { this->ended = true; }

  [[nodiscard]] bool is_pause() { return this->paused; }

  void set_pause(bool b_pause) { this->paused = b_pause; }

  [[nodiscard]] bool is_replay() { return this->replay; }

  void set_replay(bool b_replay) { this->replay = b_replay; }

  [[nodiscard]] int get_current_frame() { return this->frame; }

  void advance_frame() { advance(); }

  [[nodiscard]] int get_stage_index() { return this->index; }

  void set_stage_index(int input) { this->index = input; }

  [[nodiscard]] std::shared_ptr<ScriptInformation> get_main_script_information() { return info_main_script_; }

  void set_main_script_information(std::shared_ptr<ScriptInformation> info) { info_main_script_ = std::move(info); }

  [[nodiscard]] std::shared_ptr<ScriptInformation> get_player_script_information() { return info_player_script_; }

  void set_player_script_information(std::shared_ptr<ScriptInformation> info) { info_player_script_ = std::move(info); }

  [[nodiscard]] std::shared_ptr<PlayerInformation> get_player_object_information() { return info_player_object_; }

  void set_player_object_information(std::shared_ptr<PlayerInformation> info) { info_player_object_ = std::move(info); }

  [[nodiscard]] std::shared_ptr<ReplayInformation::StageData> get_replay_data() { return replay_stage_data_; }

  void set_replay_data(std::shared_ptr<ReplayInformation::StageData> data) { replay_stage_data_ = std::move(data); }

  [[nodiscard]] Rectangle get_stg_frame_rect() {
    auto const& area = this->rect;
    return {area.left, area.top, area.right, area.bottom};
  }

  [[nodiscard]] int get_stg_frame_min_priority() { return this->lower; }

  void set_stg_frame_min_priority(int pri) { this->lower = pri; }

  [[nodiscard]] int get_stg_frame_max_priority() { return this->upper; }

  void set_stg_frame_max_priority(int pri) { this->upper = pri; }

  [[nodiscard]] int get_shot_object_priority() { return this->shots; }

  void set_shot_object_priority(int pri) { this->shots = pri; }

  [[nodiscard]] int get_item_object_priority() { return this->items; }

  void set_item_object_priority(int pri) { this->items = pri; }

  [[nodiscard]] int get_camera_focus_permit_priority() { return this->camera; }

  void set_camera_focus_permit_priority(int pri) { this->camera = pri; }

  [[nodiscard]] Rectangle get_shot_auto_delete_clip() {
    auto const& area = this->clip;
    return {area.left, area.top, area.right, area.bottom};
  }

  void set_shot_auto_delete_clip(Rectangle input) {
    this->clip = {
      static_cast<int>(input.left),
      static_cast<int>(input.top),
      static_cast<int>(input.right),
      static_cast<int>(input.bottom)
    };
  }

  [[nodiscard]] std::shared_ptr<runtime::ScriptRandom> get_mersenne_twister() { return rand_; }

  void set_mersenne_twister_seed(int seed) {
    if (rand_) rand_->initialize_state(static_cast<std::uint32_t>(seed));
  }

  [[nodiscard]] std::int64_t get_score() { return this->score; }

  void set_score(std::int64_t input) { this->score = input; }

  void add_score(std::int64_t inc) { accumulate(this->score, inc); }

  [[nodiscard]] std::int64_t get_graze() { return this->graze; }

  void set_graze(std::int64_t input) { this->graze = input; }

  void add_graze(std::int64_t inc) { accumulate(this->graze, inc); }

  [[nodiscard]] std::int64_t get_point() { return this->point; }

  void set_point(std::int64_t input) { this->point = input; }

  void increase_points(std::int64_t inc) { accumulate(this->point, inc); }

  [[nodiscard]] int get_result() { return std::to_underlying(this->result); }

  void set_result(int input) { this->result = static_cast<Result>(input); }

  [[nodiscard]] auto get_stage_start_time() -> std::int64_t { return this->start_time; }

  auto set_stage_start_time(std::int64_t time) -> void { this->start_time = time; }

 protected:
  std::shared_ptr<ScriptInformation>            info_main_script_;
  std::shared_ptr<ScriptInformation>            info_player_script_;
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
  [[nodiscard]] std::shared_ptr<Stage> get_stage_information() { return this->stage; }

  void set_stage_information(std::shared_ptr<Stage> info) { this->stage = std::move(info); }

  [[nodiscard]] std::shared_ptr<ReplayInformation::StageData> get_stage_replay_data() { return this->replay; }

  void set_stage_replay_data(std::shared_ptr<ReplayInformation::StageData> data) { this->replay = std::move(data); }

  [[nodiscard]] std::shared_ptr<Stage> get_prev_stage_information() { return this->previous; }

  void set_prev_stage_information(std::shared_ptr<Stage> info) { this->previous = std::move(info); }

  [[nodiscard]] std::shared_ptr<PlayerInformation> get_prev_player_information() { return this->player; }

  void set_prev_player_information(std::shared_ptr<PlayerInformation> info) { this->player = std::move(info); }
};

template<class Stage>
class PackageInformation:
  public Information,
  public PackageState<
    std::shared_ptr<StageStartData<Stage>>,
    std::shared_ptr<ReplayInformation>,
    std::shared_ptr<ScriptInformation>> {
 public:
  [[nodiscard]] bool is_end() { return this->ended; }

  void set_end() { this->ended = true; }

 private:
  static auto fresh_stage() -> std::shared_ptr<StageStartData<Stage>> {
    auto next_stage = std::make_unique<StageStartData<Stage>>();
    next_stage->set_stage_information(std::make_unique<Stage>());
    return next_stage;
  }

 public:
  void initialize_stage_data() { this->initialize(fresh_stage()); }

  void finish_current_stage() { finish_package_stage(*this, fresh_stage); }

  std::shared_ptr<StageStartData<Stage>> get_next_stage_data() { return this->next; }

  void set_next_stage_data(std::shared_ptr<StageStartData<Stage>> data) { this->next = std::move(data); }

  std::vector<std::shared_ptr<StageStartData<Stage>>>& get_stage_data_list() { return this->stages; }

  [[nodiscard]] std::shared_ptr<ReplayInformation> get_replay_information() { return this->replay; }

  void set_replay_information(std::shared_ptr<ReplayInformation> info) { this->replay = std::move(info); }

  [[nodiscard]] std::shared_ptr<ScriptInformation> get_main_script_information() { return this->script; }

  void set_main_script_information(std::shared_ptr<ScriptInformation> info) { this->script = std::move(info); }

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

  void set_manage_state(int mode) noexcept { playing_ = mode == STATE_REPLAY; }

  void add_target(int key) { replay_.add(key); }

  void update_state_for_frame() {
    if (!input_) return;
    replay_.update(playing_, [&](int id) { return input_->get_virtual_key_state(id); }, [&](int id, int state) {
      if (auto key = input_->get_virtual_key(id); key != nullptr) key->set_key_state(state);
    });
  }

  [[nodiscard]] bool is_target_key_code(int code) const {
    return input_ && std::ranges::any_of(replay_.targets(), [&](int id) {
      auto key = input_->get_virtual_key(id);
      return key != nullptr && key->get_key_code() == code;
    });
  }

  [[nodiscard]] bool read_record(record::RecordBuffer const& source) { return replay_.read(source); }

  void write_record(record::RecordBuffer& target) const {
    if (!replay_.write(target)) target.clear_contents();
  }
};

// Controllers are pinned while invoking scripts. A callback can replace a scene synchronously.
template<class Host, class Stage, class Package, class End, class Save, class Info>
class SystemController {
  using StartData = StageStartData<Info>;
  using Record    = std::shared_ptr<ReplayInformation>;

  auto host() noexcept -> Host& { return static_cast<Host&>(*this); }

 protected:
  std::shared_ptr<SystemInformation>                info_system_;
  std::shared_ptr<runtime::ScriptEngineCache>       script_engine_cache_;
  std::shared_ptr<runtime::ScriptCommonDataManager> common_data_manager_;
  std::shared_ptr<End>                              end_scene_;
  std::shared_ptr<Save>                             replay_save_scene_;
  std::shared_ptr<Stage>                            stage_controller_;
  std::shared_ptr<Package>                          package_controller_;
  std::unique_ptr<ControlScriptInformation>         info_control_script_;

 public:
  engine::presentation::GameMode game_mode{engine::presentation::GameMode::automatic};
  std::optional<bool>            replay_rng_ph3{};
  int                            live_stage_seed{};

  void initialize_state(std::shared_ptr<SystemInformation> system) {
    info_system_         = std::move(system);
    common_data_manager_ = std::make_unique<runtime::ScriptCommonDataManager>(runtime::client_thread_id());
    script_engine_cache_ = std::make_unique<runtime::ScriptEngineCache>();
    info_control_script_ = std::make_unique<ControlScriptInformation>();
  }

  [[nodiscard]] auto& get_system_information() noexcept { return info_system_; }

  [[nodiscard]] auto stage_owner() const noexcept { return stage_controller_; }

  [[nodiscard]] Stage* get_stage_controller() const noexcept { return stage_controller_.get(); }

  [[nodiscard]] Package* get_package_controller() const noexcept { return package_controller_.get(); }

  [[nodiscard]] ControlScriptInformation* get_control_script_information() const noexcept {
    return info_control_script_.get();
  }

  [[nodiscard]] auto get_script_engine_cache() const { return script_engine_cache_; }

  [[nodiscard]] auto get_common_data_manager() const { return common_data_manager_; }

  void launch_scene(std::shared_ptr<ScriptInformation> player, Record const& replay, auto mount) {
    auto system = info_system_;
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

  void retry() {
    auto                       package = package_controller_ ? package_controller_->get_package_information() : nullptr;
    std::shared_ptr<StartData> start   = std::make_unique<StartData>();
    start->set_stage_information(std::make_unique<Info>());
    if (!info_system_) return;
    bool const ready = package && retry_package(*package, start);
    info_system_->clear_retry_flag();
    if (!ready) return info_system_->record_error("missing retry stage");
    host().start_stg_scene(start);
  }

  void control(auto ended) {
    if (info_system_)
      control_scene(*info_system_, package_controller_, stage_controller_, end_scene_, replay_save_scene_, [&] {
        trans_stg_end_scene();
      }, ended);
  }

  void render_scenes(auto objects) {
    if (!info_system_ || info_system_->is_error()) return;
    info_system_->render([&](SystemStep op) {
      if (op == SystemStep::objects) objects();
      if (op == SystemStep::render_end)
        if (auto scene = end_scene_) scene->render_frame();
      if (op == SystemStep::render_save)
        if (auto scene = replay_save_scene_) scene->render_frame();
    });
  }

  void start_stg_scene(std::shared_ptr<Info> stage, std::shared_ptr<ReplayInformation::StageData> replay) {
    auto next = std::make_unique<StartData>();
    next->set_stage_information(std::move(stage));
    next->set_stage_replay_data(std::move(replay));
    host().start_stg_scene(std::move(next));
  }

  void enter(std::shared_ptr<StartData> const& data) {
    if (!info_system_) return;
    if (!data || !data->get_stage_information()) return info_system_->record_error("missing stage data");
    info_system_->enter_stage([&] {
      std::shared_ptr<Stage> next = std::make_unique<Stage>(&host());
      stage_controller_           = next;
      next->initialize_state(data);
    });
  }

  void trans_stg_end_scene() {
    if (!info_system_) return;
    auto stage = stage_controller_ ? stage_controller_->get_stage_information() : nullptr;
    info_system_->enter_end(stage && stage->is_replay(), [&] {
      auto replay = host().create_replay_information();
      if (!replay) return false;
      info_system_->set_active_replay_information(replay);
      std::shared_ptr<End> next = std::make_unique<End>(&host());
      end_scene_                = next;
      next->start_scene();
      return true;
    });
  }

  void trans_replay_save_scene() {
    if (!info_system_) return;
    info_system_->enter_save([&] {
      std::shared_ptr<Save> next = std::make_unique<Save>(&host());
      replay_save_scene_         = next;
      next->start_scene();
    });
  }

  [[nodiscard]] auto record_replay(auto now) -> Record {
    if (!info_system_) return {};
    std::shared_ptr<ReplayInformation> res = std::make_unique<ReplayInformation>();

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
      auto read =
        [&](auto const& start) -> std::optional<std::pair<int, std::shared_ptr<ReplayInformation::StageData>>> {
        if (start == nullptr) {
          info_system_->record_error("missing replay stage");
          return {};
        }
        auto stage = start->get_stage_information();
        if (stage == nullptr || stage->get_replay_data() == nullptr) {
          info_system_->record_error("incomplete replay stage");
          return {};
        }
        return std::pair{stage->get_stage_index(), stage->get_replay_data()};
      };
      if (!active.collect(package->get_stage_data_list(), read, [&](int id, auto data) {
        res->set_stage_data(id, data);
      }))
        return {};
    } else {
      res->set_stage_data(0, info_last_stage->get_replay_data());
      active.append(*info_last_stage->get_replay_data());
    }

    static_cast<ReplayHeader&>(*res) = active.finish(info_last_stage->get_score(), now());
    return res;
  }

  void terminate_script_all() {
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
  std::shared_ptr<Information> info_;
  std::shared_ptr<Manager>     manager_;

 public:
  explicit PackageController(System* system) noexcept: system_(system) {}

  [[nodiscard]] auto get_system_controller() const noexcept { return system_; }

  [[nodiscard]] auto get_package_information() const noexcept { return info_; }

  [[nodiscard]] auto get_script_manager() const noexcept { return manager_; }

  [[nodiscard]] auto get_main_object_manager() const {
    using Objects = decltype(manager_->get_object_manager());
    return manager_ ? manager_->get_object_manager() : Objects{};
  }

  void initialize(int role, auto log, auto clock) {
    if (!system_) return;
    auto system = system_->get_system_information();
    if (!system) return;
    auto main = system->get_main_script_information();
    if (!main) return system->record_error("missing package script");
    info_        = std::make_unique<Information>();
    manager_     = std::make_unique<Manager>(system_);
    auto current = manager_;
    auto state   = info_;
    state->set_main_script_information(main);
    auto path = main->get_script_path();
    log(path);
    if (!launch(current, {path, role})) return system->record_error(script::from_script_text(current->load_error()));
    state->set_package_start_time(clock());
  }

  void run_frame_step() {
    auto current = manager_;
    if (!current) return;
    package_work([&] { current->run_frame_step(); }, [&] {
      return current == manager_ && current->has_closing_scripts();
    });
  }

  void render_frame() const noexcept {}
};

template<class System, class Manager, auto stage_event>
class ExtensionController {
  using Step = ExtensionStep;
  System*                  system_{};
  Extension                kind_{};
  std::shared_ptr<Manager> manager_;
  std::uint64_t            epoch_{};

  void release(Step op, auto const& stage) {
    if (op == Step::finalize) finish_extension(manager_);
    if (op == Step::leave && stage)
      if (auto scripts = stage->get_script_manager_r(); scripts != nullptr) scripts->request_event_all(stage_event(pause_leave));
  }

 public:
  static constexpr int pause_enter = 16;
  static constexpr int pause_leave = 17;

  explicit ExtensionController(System* system, Extension kind) noexcept: system_(system), kind_(kind) {}

  [[nodiscard]] auto get_script_manager() const noexcept { return manager_; }

  void start_scene() {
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
          if (auto scripts = stage->get_script_manager_r(); scripts != nullptr) scripts->request_event_all(stage_event(pause_enter));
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

  void tick(auto reset) {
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
    info->resolve_extension(kind_, state.get(), info->is_package_mode(), value.is_integer() ? static_cast<double>(value.as_int()) : value.as_real(), [&](Step op) {
      if (token != epoch_) return;
      if (op == Step::go_end) system_->trans_stg_end_scene();
      else if (op == Step::go_save) system_->trans_replay_save_scene();
      else if (op == Step::reset_input) reset();
      else release(op, stage);
    });
  }

  void render_frame() {
    if (auto current = manager_) current->render_frame();
  }

  void finish_sequence() {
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
