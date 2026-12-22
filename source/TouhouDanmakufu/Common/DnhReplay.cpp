#include "DnhReplay.hpp"
import std;
namespace {
namespace stg = engine::stg;
bool snapshot(ScriptCommonData& area, stg::ReplayValues& values)
{
    RecordBuffer record;
    if (!area.WriteRecord(record)) return false;
    for (auto const& key : record.GetKeyList()) {
        if (record.GetEntryType(key) != RecordEntry::TYPE_UNKNOWN) continue;
        auto& bytes = record.GetEntry(key)->GetBufferRef();
        values[key] = std::ranges::to<stg::ReplayBytes>(std::as_bytes(std::span(bytes.GetPointer(), bytes.GetSize())));
    }
    return true;
}
bool restore(stg::ReplayValues& values, ScriptCommonData& area)
{
    RecordBuffer record;
    for (auto& [key, bytes] : values) {
        record.SetRecordAsInteger(key + "_size", int(bytes.size()));
        record.SetRecord(key, bytes.data(), DWORD(bytes.size()));
    }
    return area.ReadRecord(record, true);
}
}
ReplayInformation::ReplayInformation() : userData_(std::make_unique<ScriptCommonData>()) {}
std::vector<int> ReplayInformation::GetStageIndexList()
{
    return mapStageData_ | std::views::keys | std::ranges::to<std::vector<int>>();
}
std::wstring ReplayInformation::GetDateAsString() { return date.format(); }
void ReplayInformation::SetUserData(std::string key, gstd::value val) { userData_->SetValue(key, val); }
gstd::value ReplayInformation::GetUserData(std::string key) { return userData_->GetValue(key); }
bool ReplayInformation::IsUserDataExists(std::string key) { return userData_->IsExists(key); }

bool ReplayInformation::SaveToFile(std::wstring scriptPath, int index)
{
    stg::ReplayData data;
    static_cast<stg::ReplayHeader&>(data) = *this;
    if (index <= 0 || !snapshot(*userData_, data.user_data)) return false;
    for (auto& [id, source] : mapStageData_) {
        if (source == NULL) return false;
        auto keys = source->GetReplayKeyRecord();
        if (keys == NULL || !KeyReplayManager::ValidateRecord(*keys)) return false;
        auto& stage = data.stages[id] = *source;
        stage.key_record.resize(keys->GetRecordAsInteger("count"));
        if (!stage.key_record.empty() && !keys->GetRecord("data", stage.key_record.data(), keys->GetEntrySize("data"))) return false;
    }
    return stg::save_replay(stg::ReplayCatalog(scriptPath).path(index), data);
}
static ref_count_ptr<ReplayInformation> adapt(stg::ReplayData data)
{
    ref_count_ptr<ReplayInformation> result = new ReplayInformation();
    static_cast<stg::ReplayHeader&>(*result) = std::move(static_cast<stg::ReplayHeader&>(data));
    ScriptCommonData values;
    if (!restore(data.user_data, values)) return NULL;
    for (auto const& key : values.GetKeyList()) result->SetUserData(key, values.GetValue(key));
    for (auto& [id, source] : data.stages) {
        ref_count_ptr<ReplayInformation::StageData> stage = new ReplayInformation::StageData();
        auto record = stage->GetReplayKeyRecord();
        record->SetRecordAsInteger("count", int(source.key_record.size()));
        record->SetRecord("data", source.key_record.data(), DWORD(source.key_record.size()*sizeof(stg::ReplayKey)));
        source.key_record = {};
        static_cast<stg::StageReplayData&>(*stage) = std::move(source);
        result->SetStageData(id, stage);
    }
    return result;
}
ref_count_ptr<ReplayInformation> ReplayInformation::CreateFromFile(std::wstring scriptPath, std::wstring fileName)
{
    return CreateFromFile(stg::ReplayCatalog(scriptPath).directory + fileName);
}
ref_count_ptr<ReplayInformation> ReplayInformation::CreateFromFile(std::wstring path)
{
    auto data = stg::load_replay(path);
    return data ? adapt(std::move(*data)) : NULL;
}
double ReplayInformation::StageData::GetFramePerSecondAvarage() { return average_fps(); }
std::set<std::string> ReplayInformation::StageData::GetCommonDataAreaList()
{
    return common_data | std::views::keys | std::ranges::to<std::set<std::string>>();
}
std::shared_ptr<ScriptCommonData> ReplayInformation::StageData::GetCommonData(std::string area)
{
    std::shared_ptr<ScriptCommonData> result = std::make_unique<ScriptCommonData>();
    auto it = common_data.find(area);
    if (it != common_data.end() && !restore(it->second, *result)) return NULL;
    return result;
}
void ReplayInformation::StageData::SetCommonData(std::string area, std::shared_ptr<ScriptCommonData> data)
{
    auto& values = common_data[area];
    values.clear();
    if (data != NULL && !snapshot(*data, values)) values.clear();
}
void ReplayInformationManager::UpdateInformationList(std::wstring script)
{
    mapInfo_.clear();
    for (auto& [slot, data] : stg::ReplayCatalog(script).scan()) {
        auto info = adapt(std::move(data));
        if (info != NULL) mapInfo_[slot] = info;
    }
}
std::vector<int> ReplayInformationManager::GetIndexList()
{
    return mapInfo_ | std::views::keys | std::ranges::to<std::vector<int>>();
}
ref_count_ptr<ReplayInformation> ReplayInformationManager::GetInformation(int index)
{
    return mapInfo_.contains(index) ? mapInfo_.at(index) : NULL;
}
