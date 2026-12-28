module dnc.engine.stg.system;
import dnc.engine.platform.input_map;

namespace engine::stg {
using record::RecordBuffer;
using record::RecordEntry;
using runtime::ScriptCommonData;

namespace {
auto snapshot(ScriptCommonData& area, ReplayValues& values, bool typed) -> bool {
  if (typed) {
    unsigned budget = 1u << 20;
    for (auto const& key: area.get_key_list()) {
      auto node = area.typed_value(key, budget);
      if (!node) return false;
      auto& payload = values[key];
      if (*node) {
        auto encoded = record::encode_common(**node);
        if (!encoded) return false;
        payload.append_range(std::as_bytes(std::span(*encoded)));
      }
    }
    return true;
  }
  RecordBuffer record;
  if (!area.write_record(record)) return false;
  for (auto const& key: record.get_key_list()) {
    if (record.get_entry_type(key) != RecordEntry::TYPE_UNKNOWN) continue;
    auto* entry = record.get_entry(key);
    if (!entry) return false;
    auto& bytes = entry->get_buffer_ref();
    values[key] = std::ranges::to<ReplayBytes>(std::as_bytes(std::span(bytes.get_pointer(), bytes.get_size())));
  }
  return true;
}

auto restore(ReplayValues& values, ScriptCommonData& area, bool typed) -> bool {
  if (typed) {
    for (auto const& [key, bytes]: values) {
      std::optional<record::CommonValue> node;
      if (!bytes.empty()) {
        auto decoded = record::decode_common(replay_chars(bytes));
        if (!decoded) return false;
        node = std::move(*decoded);
      }
      if (!area.read_typed_value(key, node)) return false;
    }
    return true;
  }
  RecordBuffer record;
  for (auto& [key, bytes]: values) {
    if (
      !std::in_range<int>(bytes.size())
      || !record.set_record_as_integer(key + "_size", static_cast<int>(bytes.size()))
      || !record.set_record(key, bytes.data(), bytes.size())
    )
      return false;
  }
  return area.read_record(record, true);
}
}  // namespace

ReplayInformation::StageData::StageData(): record_key_(std::make_unique<RecordBuffer>()) {
  if (!record_key_->set_record_as_integer("count", 0) || !record_key_->set_record("data", nullptr, 0))
    record_key_.reset();
}

ReplayInformation::ReplayInformation(): user_data_(std::make_unique<ScriptCommonData>()) {}

auto ReplayInformation::get_stage_index_list() -> std::vector<int> {
  return map_stage_data_ | std::views::keys | std::ranges::to<std::vector<int>>();
}

auto ReplayInformation::get_date_as_string() -> std::string { return date.format(); }

auto ReplayInformation::set_user_data(std::string const& key, script::ScriptValue const& val) -> void {
  user_data_->set_value(key, val);
}

auto ReplayInformation::get_user_data(std::string const& key) -> script::ScriptValue {
  return user_data_->get_value(key);
}

auto ReplayInformation::is_user_data_exists(std::string const& key) -> bool { return user_data_->is_exists(key); }

auto ReplayInformation::save_to_file(std::string const& script_path, int index) -> bool {
  ReplayData data;
  static_cast<ReplayHeader&>(data) = *this;
  bool const typed = data.format != ReplayFormat::classic;
  if (index <= 0 || !snapshot(*user_data_, data.user_data, typed)) return false;
  for (auto& [id, source]: map_stage_data_) {
    if (source == nullptr) return false;
    auto keys = source->get_replay_key_record();
    if (keys == nullptr || !input::KeyReplayManager::valid(*keys)) return false;
    auto& stage = data.stages[id] = *source;
    if (!source->export_areas(stage, typed)) return false;
    stage.key_record.resize(static_cast<std::size_t>(keys->get_record_as_integer("count")));
    if (
      !stage.key_record.empty()
      && !keys->get_record("data", stage.key_record.data(), std::span(stage.key_record).size_bytes())
    )
      return false;
  }
  return save_replay(ReplayCatalog(script_path).path(index), data);
}

namespace {
auto adapt(ReplayData data) -> std::shared_ptr<ReplayInformation> {
  std::shared_ptr<ReplayInformation> result = std::make_unique<ReplayInformation>();
  static_cast<ReplayHeader&>(*result)       = std::move(static_cast<ReplayHeader&>(data));
  ScriptCommonData values;
  bool const typed = data.format != ReplayFormat::classic;
  if (!restore(data.user_data, values, typed)) return nullptr;
  for (auto const& key: values.get_key_list()) result->set_user_data(key, values.get_value(key));
  for (auto& [id, source]: data.stages) {
    std::shared_ptr<ReplayInformation::StageData> stage  = std::make_unique<ReplayInformation::StageData>();
    auto                                          record = stage->get_replay_key_record();
    if (
      !record
      || !std::in_range<int>(source.key_record.size())
      || !record->set_record_as_integer("count", static_cast<int>(source.key_record.size()))
      || !record->set_record("data", source.key_record.data(), std::span(source.key_record).size_bytes())
    )
      return {};
    source.key_record                     = {};
    static_cast<StageReplayData&>(*stage) = std::move(source);
    if (!stage->import_areas(typed)) return {};
    result->set_stage_data(id, stage);
  }
  return result;
}
}  // namespace

auto ReplayInformation::create_from_file(std::string const& script_path, std::string const& source_filename)
  -> std::shared_ptr<ReplayInformation> {
  return create_from_file(ReplayCatalog(script_path).directory + source_filename);
}

auto ReplayInformation::create_from_file(std::string const& location) -> std::shared_ptr<ReplayInformation> {
  auto data = load_replay(location);
  return data ? adapt(std::move(*data)) : nullptr;
}

auto ReplayInformation::StageData::get_frame_per_second_average() -> double { return average_fps(); }

auto ReplayInformation::StageData::import_areas(bool typed) -> bool {
  for (auto& [name, values]: common_data)
    if (!restore(values, areas_[name], typed)) return false;
  common_data.clear();
  return true;
}

auto ReplayInformation::StageData::export_areas(StageReplayData& target, bool typed) -> bool {
  for (auto& [name, area]: areas_)
    if (!snapshot(area, target.common_data[name], typed)) return false;
  return true;
}

auto ReplayInformation::StageData::get_common_data_area_list() -> std::set<std::string> {
  return areas_ | std::views::keys | std::ranges::to<std::set<std::string>>();
}

auto ReplayInformation::StageData::get_common_data(std::string const& area)
  -> std::shared_ptr<runtime::ScriptCommonData> {
  std::shared_ptr<runtime::ScriptCommonData> result = std::make_unique<ScriptCommonData>();
  if (auto it = areas_.find(area); it != areas_.end()) result->copy(it->second);
  return result;
}

auto ReplayInformation::StageData::set_common_data(
  std::string const&                                area,
  std::shared_ptr<runtime::ScriptCommonData> const& data
) -> void {
  auto& snapshot_area = areas_[area];
  if (data) snapshot_area.copy(*data);
  else snapshot_area.clear();
}

auto ReplayInformationManager::update_information_list(std::string const& script) -> void {
  map_info_.clear();
  for (auto& [slot, data]: ReplayCatalog(script).scan()) {
    auto info = adapt(std::move(data));
    if (info != nullptr) map_info_[slot] = info;
  }
}

auto ReplayInformationManager::get_index_list() -> std::vector<int> {
  return map_info_ | std::views::keys | std::ranges::to<std::vector<int>>();
}

auto ReplayInformationManager::get_information(int index) -> std::shared_ptr<ReplayInformation> {
  auto const found = map_info_.find(index);
  return found == map_info_.end() ? nullptr : found->second;
}
}  // namespace engine::stg
