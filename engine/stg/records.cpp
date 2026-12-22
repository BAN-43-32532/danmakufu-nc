module dnc.engine.stg.records;
import dnc.engine.platform.input_map;

namespace engine::stg {
using record::RecordBuffer;
using record::RecordEntry;
using runtime::ScriptCommonData;

namespace {
bool snapshot(ScriptCommonData& area, ReplayValues& values) {
  RecordBuffer record;
  if (!area.WriteRecord(record)) return false;
  for (auto const& key: record.GetKeyList()) {
    if (record.GetEntryType(key) != RecordEntry::TYPE_UNKNOWN) continue;
    auto* entry = record.GetEntry(key);
    if (!entry) return false;
    auto& bytes = entry->GetBufferRef();
    values[key] = std::ranges::to<ReplayBytes>(std::as_bytes(std::span(bytes.GetPointer(), bytes.GetSize())));
  }
  return true;
}

bool restore(ReplayValues& values, ScriptCommonData& area) {
  RecordBuffer record;
  for (auto& [key, bytes]: values) {
    if (
      !std::in_range<int>(bytes.size())
      || !record.SetRecordAsInteger(key + "_size", static_cast<int>(bytes.size()))
      || !record.SetRecord(key, bytes.data(), bytes.size())
    )
      return false;
  }
  return area.ReadRecord(record, true);
}
}  // namespace

ReplayInformation::StageData::StageData(): recordKey_(std::make_unique<RecordBuffer>()) {
  if (!recordKey_->SetRecordAsInteger("count", 0) || !recordKey_->SetRecord("data", nullptr, 0)) recordKey_.reset();
}

ReplayInformation::ReplayInformation(): userData_(std::make_unique<ScriptCommonData>()) {}

std::vector<int> ReplayInformation::GetStageIndexList() {
  return mapStageData_ | std::views::keys | std::ranges::to<std::vector<int>>();
}

std::wstring ReplayInformation::GetDateAsString() { return date.format(); }

void ReplayInformation::SetUserData(std::string const& key, script::ScriptValue const& val) {
  userData_->SetValue(key, val);
}

script::ScriptValue ReplayInformation::GetUserData(std::string const& key) { return userData_->GetValue(key); }

bool ReplayInformation::IsUserDataExists(std::string const& key) { return userData_->IsExists(key); }

bool ReplayInformation::SaveToFile(std::wstring const& scriptPath, int index) {
  ReplayData data;
  static_cast<ReplayHeader&>(data) = *this;
  if (index <= 0 || !snapshot(*userData_, data.user_data)) return false;
  for (auto& [id, source]: mapStageData_) {
    if (source == nullptr) return false;
    auto keys = source->GetReplayKeyRecord();
    if (keys == nullptr || !input::KeyReplayManager::valid(*keys)) return false;
    auto& stage = data.stages[id] = *source;
    stage.key_record.resize(static_cast<std::size_t>(keys->GetRecordAsInteger("count")));
    if (
      !stage.key_record.empty()
      && !keys->GetRecord("data", stage.key_record.data(), std::span(stage.key_record).size_bytes())
    )
      return false;
  }
  return save_replay(ReplayCatalog(scriptPath).path(index), data);
}

namespace {
std::shared_ptr<ReplayInformation> adapt(ReplayData data) {
  std::shared_ptr<ReplayInformation> result = std::make_unique<ReplayInformation>();
  static_cast<ReplayHeader&>(*result)       = std::move(static_cast<ReplayHeader&>(data));
  ScriptCommonData values;
  if (!restore(data.user_data, values)) return nullptr;
  for (auto const& key: values.GetKeyList()) result->SetUserData(key, values.GetValue(key));
  for (auto& [id, source]: data.stages) {
    std::shared_ptr<ReplayInformation::StageData> stage  = std::make_unique<ReplayInformation::StageData>();
    auto                                          record = stage->GetReplayKeyRecord();
    if (
      !record
      || !std::in_range<int>(source.key_record.size())
      || !record->SetRecordAsInteger("count", static_cast<int>(source.key_record.size()))
      || !record->SetRecord("data", source.key_record.data(), std::span(source.key_record).size_bytes())
    )
      return {};
    source.key_record                     = {};
    static_cast<StageReplayData&>(*stage) = std::move(source);
    result->SetStageData(id, stage);
  }
  return result;
}
}  // namespace

std::shared_ptr<ReplayInformation>
ReplayInformation::CreateFromFile(std::wstring const& scriptPath, std::wstring const& fileName) {
  return CreateFromFile(ReplayCatalog(scriptPath).directory + fileName);
}

std::shared_ptr<ReplayInformation> ReplayInformation::CreateFromFile(std::wstring const& location) {
  auto data = load_replay(location);
  return data ? adapt(std::move(*data)) : nullptr;
}

double ReplayInformation::StageData::GetFramePerSecondAvarage() { return average_fps(); }

std::set<std::string> ReplayInformation::StageData::GetCommonDataAreaList() {
  return common_data | std::views::keys | std::ranges::to<std::set<std::string>>();
}

std::shared_ptr<runtime::ScriptCommonData> ReplayInformation::StageData::GetCommonData(std::string const& area) {
  std::shared_ptr<runtime::ScriptCommonData> result = std::make_unique<ScriptCommonData>();
  auto                                       it     = common_data.find(area);
  if (it != common_data.end() && !restore(it->second, *result)) return nullptr;
  return result;
}

void ReplayInformation::StageData::SetCommonData(
  std::string const&                                area,
  std::shared_ptr<runtime::ScriptCommonData> const& data
) {
  auto& values = common_data[area];
  values.clear();
  if (data != nullptr && !snapshot(*data, values)) values.clear();
}

void ReplayInformationManager::UpdateInformationList(std::wstring const& script) {
  mapInfo_.clear();
  for (auto& [slot, data]: ReplayCatalog(script).scan()) {
    auto info = adapt(std::move(data));
    if (info != nullptr) mapInfo_[slot] = info;
  }
}

std::vector<int> ReplayInformationManager::GetIndexList() {
  return mapInfo_ | std::views::keys | std::ranges::to<std::vector<int>>();
}

std::shared_ptr<ReplayInformation> ReplayInformationManager::GetInformation(int index) {
  auto const found = mapInfo_.find(index);
  return found == mapInfo_.end() ? nullptr : found->second;
}
}  // namespace engine::stg
