#include "DnhCommon.hpp"
import std;
#include "DnhGcLibImpl.hpp"
import dnc.engine.unicode;
import dnc.engine.platform;
import dnc.engine.stg.metadata;

namespace {
namespace stg = engine::stg;
using Info = ref_count_ptr<ScriptInformation>;
Info adapt(stg::ScriptMetadata data)
{
    Info info = new ScriptInformation();
    info->SetType(static_cast<int>(data.type));
    info->SetScriptPath(std::move(data.path));
    info->SetArchivePath(std::move(data.archive));
    info->SetID(std::move(data.id));
    info->SetTitle(std::move(data.title));
    info->SetText(std::move(data.text));
    info->SetImagePath(std::move(data.image));
    info->SetSystemPath(std::move(data.system));
    info->SetBackgroundPath(std::move(data.background));
    info->SetBgmPath(std::move(data.bgm));
    info->SetReplayName(std::move(data.replay_name));
    info->SetPlayerList(std::move(data.players));

    return info;
}
std::vector<Info> adapt_list(std::vector<stg::ScriptMetadata> values)
{
    std::vector<Info> result;
    for (auto& value : values) result.emplace_back(adapt(std::move(value)));
    return result;
}
}
const std::wstring ScriptInformation::DEFAULT = L"DEFAULT";

ref_count_ptr<ScriptInformation> ScriptInformation::CreateScriptInformation(std::wstring pathScript, bool bNeedHeader, std::wstring* error)
{
	ref_count_ptr<FileReader> reader = FileManager::GetBase()->GetFileReader(pathScript);
	if (reader == NULL || !reader->Open()) {
		Logger::WriteWarn(ErrorUtility::GetFileNotFoundErrorMessage(pathScript));
		return NULL;
	}

	int size = reader->GetFileSize();
	if (size < 0) return {};
	std::string source(size, '\0');
	if (size && reader->Read(source.data(), size) != DWORD(size)) return {};
	return CreateScriptInformation(pathScript, L"", std::move(source), bNeedHeader, error);
}
ref_count_ptr<ScriptInformation> ScriptInformation::CreateScriptInformation(std::wstring pathScript, std::wstring pathArchive, std::string source, bool bNeedHeader, std::wstring* error)
{
    auto data = stg::parse_metadata({pathScript, pathArchive, std::as_bytes(std::span(source)), bNeedHeader});
    if (data) return adapt(std::move(*data));
    if (error && data.error().line)
        *error = ErrorUtility::GetParseErrorMessage(pathScript, int(data.error().line), data.error().message);
    return {};
}
bool ScriptInformation::IsExcludeExtention(std::wstring ext) { return stg::excluded_extension(ext); }
std::vector<Info> ScriptInformation::CreatePlayerScriptInformationList()
{
    std::vector<Info> result;
    for (auto const& path : stg::player_paths({pathScript_, PathProperty::GetModuleDirectory(), listPlayer_})) {
        auto info = CreateScriptInformation(path);
        if (info != NULL && info->GetType() == TYPE_PLAYER) result.push_back(info);
    }
    return result;
}
std::vector<Info> ScriptInformation::CreateScriptInformationList(std::wstring path, bool need)
{
    return adapt_list(stg::scan_metadata(path, need));
}
void ScriptInformation::SortPlayerList(std::vector<Info>& players)
{
    stg::sort_players(players, std::identity{}, PlayerListSort{});
}
std::vector<Info> ScriptInformation::FindPlayerScriptInformationList(std::wstring dir)
{
    return adapt_list(stg::find_players(dir));
}

/**********************************************************
//ErrorDialog
**********************************************************/
bool ErrorDialog::ShowModal(std::wstring msg)
{
	if (headless) return false;
	auto const text = engine::text::to_utf8(msg).value_or("Unknown error");
	auto const log = PathProperty::GetModuleDirectory() + PathProperty::GetModuleName() + L".log";
	auto const path = GetFileAttributesW(log.c_str()) == INVALID_FILE_ATTRIBUTES
		? std::string{} : engine::text::to_utf8(log).value_or("");
	std::string_view body(text);
	auto take_line = [&] {
		auto line = body.substr(0, body.find_first_of("\r\n"));
		body.remove_prefix(line.size());
		while (!body.empty() && (body.front() == '\r' || body.front() == '\n')) body.remove_prefix(1);
		return line;
	};
	auto const first = take_line();
	bool const split = !body.empty() && first.size() <= 120;
	auto const summary = split ? take_line() : first;
	return engine::platform::show_error_dialog({
		.heading = split ? first : "Application error", .summary = summary, .details = body,
		.log_path = path, .owner_hwnd = owner_
	}) == engine::platform::DialogAction::closed;
}
