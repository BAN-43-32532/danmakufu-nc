#include "DirectSound.hpp"
#include "../Compatibility.hpp"
#include <algorithm>
#include <expected>
#include <cstdio>
#include <span>
#include <utility>
import dnh.engine.core;

using namespace gstd;
using namespace directx;
namespace audio = engine::audio;

namespace directx {
struct AudioSession {
	engine::EngineContext context;
	bool silent;
	bool trace{};
	uint64_t frame{1};
	long lastError{};
	std::vector<audio::VoiceActivity> activity;
	explicit AudioSession(bool headless)
		: context{audio::AudioSystem(headless ? audio::audio_output_mode::silent_virtual_clock : audio::audio_output_mode::auto_xaudio2)},
		  silent(headless), trace(headless && GetEnvironmentVariableW(L"DNH_AUDIO_TRACE", nullptr, 0) > 0) {}
};

struct SoundVoice {
	std::weak_ptr<AudioSession> owner;
	engine::VoiceHandle handle;
	~SoundVoice() {
		if (auto session = owner.lock())
			[[maybe_unused]] auto result = session->context.audio.destroy_voice(handle);
	}
};

// Each call to GetFileReader opens a distinct cursor, including for archived entries.
} // namespace directx

DirectSoundManager* DirectSoundManager::thisBase_ = nullptr;
bool DirectSoundManager::Initialize(HWND, bool silent)
{
	if (thisBase_) return false;
	thisBase_ = this;
	session_ = std::make_shared<AudioSession>(silent);
	for (int i = 0; i < 3; ++i) CreateSoundDivision(i);
	return true;
}
DirectSoundManager::~DirectSoundManager()
{
	if (thisBase_ == this) thisBase_ = nullptr;
	if (session_) Clear();
	session_.reset();
}
void DirectSoundManager::Clear()
{
	decltype(mapPlayer_) old;
	{
		Lock guard(lock_);
		old.swap(mapPlayer_);
	}
	for (auto& [path, players] : old)
		for (auto& player : players) player->Stop();
}
auto DirectSoundManager::voice_counts() const -> std::pair<uint64_t, uint64_t>
{
	auto status = session_->context.audio.output_status();
	return {status.voices_created, status.voices_played};
}
void DirectSoundManager::Update()
{
	auto& system = session_->context.audio;
	if (session_->trace) ++session_->frame;
	if (session_->silent && !system.advance(1.0 / 60.0)) Logger::WriteTop(L"Audio clock error");
	auto status = system.output_status();
	if (status.hresult != session_->lastError) {
		session_->lastError = status.hresult;
		Logger::WriteTop(StringUtility::Format(L"XAudio2 HRESULT=0x%08X, silent=%d", status.hresult,
			status.mode == audio::audio_output_mode::silent_virtual_clock));
	}
	// Destroy voices after releasing the manager lock.
	std::list<ref_count_ptr<SoundPlayer>> retired;
	{
		Lock guard(lock_);
		auto& activity = session_->activity;
		system.read_activity(activity);
		for (auto it = mapPlayer_.begin(); it != mapPlayer_.end();) {
			auto& players = it->second;
			for (auto next = players.begin(); next != players.end();) {
				auto player = next++;
				auto handle = (*player)->voice_->handle;
				auto state = handle.index < activity.size() ? activity[handle.index] : audio::VoiceActivity{};
				if (!woo::keep_player(state.generation == handle.generation, state.auto_delete, state.playing))
					retired.splice(retired.end(), players, player);
			}
			if (it->second.empty()) it = mapPlayer_.erase(it);
			else ++it;
		}
	}
	if (panelInfo_ != NULL) panelInfo_->Update(this);
}
ref_count_ptr<SoundPlayer> DirectSoundManager::GetPlayer(std::wstring path, bool createAlways)
{
	auto& system = session_->context.audio;
	if (!createAlways) {
		Lock guard(lock_);
		if (auto it = mapPlayer_.find(path); it != mapPlayer_.end())
			for (auto& player : it->second)
				if (system.sample_rate(player->voice_->handle)) return player;
	}
	path = PathProperty::GetUnique(path);
	auto reader = FileManager::GetBase()->GetFileReader(path);
	if (reader == NULL || !reader->Open() || reader->GetFileSize() <= 64) {
		Logger::WriteTop(ErrorUtility::GetFileNotFoundErrorMessage(path));
		return NULL;
	}
	auto const fileBytes = static_cast<uint64_t>(reader->GetFileSize());
	auto handle = system.create_voice({fileBytes,
		[reader, lock = std::make_unique<CriticalSection>()](uint64_t offset, std::span<std::byte> out) mutable -> size_t {
			Lock guard(*lock);
			if (out.empty()) return reader->Seek(static_cast<LONG>(offset)) != FALSE;
			return reader->Read(out.data(), static_cast<DWORD>(out.size()));
		}});
	if (!handle) {
		Logger::WriteTop(L"Audio decode failed: " + path);
		return NULL;
	}
	ref_count_ptr<SoundPlayer> player = new SoundPlayer(std::make_unique<SoundVoice>(session_, *handle), path);
	player->fileBytes_ = fileBytes;
	Lock guard(lock_);
	mapPlayer_[path].push_back(player);
	return player;
}
ref_count_ptr<SoundDivision> DirectSoundManager::CreateSoundDivision(int index)
{
	if (index < 0 || index > SoundDivision::DIVISION_VOICE) return NULL;
	Lock guard(lock_);
	auto& div = mapDivision_[index];
	if (div == NULL) {
		div = new SoundDivision();
		div->session_ = session_;
		div->index_ = index;
	}
	return div;
}
ref_count_ptr<SoundDivision> DirectSoundManager::GetSoundDivision(int index)
{
	Lock guard(lock_);
	auto it = mapDivision_.find(index);
	if (it == mapDivision_.end()) return NULL;
	return it->second;
}
void SoundDivision::SetVolumeRate(double rate)
{
	if (auto owner = session_.lock())
		if (owner->context.audio.set_division_volume(static_cast<audio::division>(index_), rate))
			rateVolume_ = std::clamp(rate, 0.0, 100.0);
}
ref_count_ptr<SoundInfo> DirectSoundManager::GetSoundInfo(std::wstring path)
{
	Lock guard(lock_);
	auto it = mapInfo_.find(PathProperty::GetFileName(path));
	if (it == mapInfo_.end()) return NULL;
	return it->second;
}
std::vector<ref_count_ptr<SoundInfo>> DirectSoundManager::GetSoundInfoList()
{
	Lock guard(lock_);
	std::vector<ref_count_ptr<SoundInfo>> result;
	for (auto& [name, info] : mapInfo_) result.push_back(info);
	return result;
}
void DirectSoundManager::SetFadeDeleteAll()
{
	Lock guard(lock_);
	for (auto& [path, players] : mapPlayer_)
		for (auto& p : players) p->SetFadeDelete(SoundPlayer::FADE_DEFAULT);
}

SoundPlayer::SoundPlayer(std::unique_ptr<SoundVoice> voice, std::wstring path)
	: voice_(std::move(voice)), path_(std::move(path)) {}
SoundPlayer::~SoundPlayer() = default;
void SoundPlayer::SetSoundDivision(ref_count_ptr<SoundDivision> div)
{
	if (div != NULL) SetSoundDivision(div->index_);
}
bool SoundPlayer::Play() { PlayStyle style; return Play(style); }
bool SoundPlayer::Play(PlayStyle& style)
{
	auto s = voice_->owner.lock();
	if (!s) return false;
	audio::PlayParams p{style.GetStartTime(), style.IsLoopEnable(), style.GetLoopStartTime(),
		style.GetLoopEndTime()};
	auto snapshot = s->context.audio.voice_snapshot(voice_->handle);
	if (!snapshot) return false;
	p.resume_from_pause = style.IsRestart();
	p.retrigger_if_playing = woo::retrigger(fileBytes_, snapshot->stream);
	if (auto manager = DirectSoundManager::GetBase(); manager && !p.retrigger_if_playing) {
		auto info = manager->GetSoundInfo(path_);
		if (info != NULL) woo::apply_sound_info(p, info->GetLoopStartTime(), info->GetLoopEndTime());
	}
	auto& audio = s->context.audio;
	if (!s->trace) return audio.play(voice_->handle, p).has_value();
	// The headless game advances on one thread. Count starts, including accepted restarts.
	auto before = audio.output_status().voices_played;
	auto result = audio.play(voice_->handle, p);
	std::printf("audio_event frame=%llu active=%d local=%d started=%llu file=%ls\n",
		s->frame, snapshot->playing, p.retrigger_if_playing, audio.output_status().voices_played - before,
		PathProperty::GetFileName(path_).c_str());
	return result.has_value();
}
WAVEFORMATEX SoundPlayer::GetWaveFormat()
{
	WAVEFORMATEX format{};
	if (auto s = voice_->owner.lock()) {
		auto snapshot = s->context.audio.voice_snapshot(voice_->handle);
		if (snapshot) {
			format.wFormatTag = WAVE_FORMAT_IEEE_FLOAT;
			format.nSamplesPerSec = snapshot->stream.sample_rate;
			format.nChannels = snapshot->stream.channels;
			format.wBitsPerSample = 32;
			format.nBlockAlign = format.nChannels * sizeof(float);
			format.nAvgBytesPerSec = format.nSamplesPerSec * format.nBlockAlign;
		}
	}
	return format;
}
bool SoundPlayer::Stop()
{
	auto s = voice_->owner.lock();
	return s && s->context.audio.stop(voice_->handle);
}
bool SoundPlayer::IsPlaying()
{
	auto s = voice_->owner.lock();
	return s && s->context.audio.is_playing(voice_->handle);
}
bool SoundPlayer::Seek(double time)
{
	auto s = voice_->owner.lock();
	return s && s->context.audio.seek(voice_->handle, time);
}
bool SoundPlayer::SetVolumeRate(double rate)
{
	auto s = voice_->owner.lock();
	return s && s->context.audio.set_volume(voice_->handle, rate);
}
bool SoundPlayer::SetPanRate(double rate)
{
	auto s = voice_->owner.lock();
	return s && s->context.audio.set_pan(voice_->handle, rate);
}
void SoundPlayer::SetSoundDivision(int index)
{
	if (index >= 0 && index <= SoundDivision::DIVISION_VOICE)
		if (auto s = voice_->owner.lock()) [[maybe_unused]] auto result = s->context.audio.set_division(voice_->handle, static_cast<audio::division>(index));
}
void SoundPlayer::SetFade(double rate)
{
	if (auto s = voice_->owner.lock()) [[maybe_unused]] auto result = s->context.audio.set_fade(voice_->handle, rate);
}
void SoundPlayer::SetFadeDelete(double rate)
{
	if (auto s = voice_->owner.lock()) [[maybe_unused]] auto result = s->context.audio.set_fade_delete(voice_->handle, rate);
}
void SoundPlayer::SetAutoDelete(bool enabled)
{
	if (auto s = voice_->owner.lock()) [[maybe_unused]] auto result = s->context.audio.set_auto_delete(voice_->handle, enabled);
}
void SoundPlayer::Delete()
{
	if (auto s = voice_->owner.lock()) [[maybe_unused]] auto result = s->context.audio.destroy_voice(voice_->handle);
}
double SoundPlayer::GetVolumeRate()
{
	auto s = voice_->owner.lock();
	return s ? s->context.audio.volume(voice_->handle).value_or(0) : 0;
}
double SoundPlayer::GetFadeVolumeRate()
{
	auto s = voice_->owner.lock();
	return s ? s->context.audio.fade_rate(voice_->handle).value_or(0) : 0;
}

bool DirectSoundManager::AddSoundInfoFromFile(std::wstring path)
{
	bool res = false;
	FileManager* fileManager = FileManager::GetBase();
	ref_count_ptr<FileReader> reader = fileManager->GetFileReader(path);
	if (reader == NULL || !reader->Open()) {
		Logger::WriteTop(ErrorUtility::GetFileNotFoundErrorMessage(path));
		return false;
	}

	int sizeFile = reader->GetFileSize();
	std::vector<char> text;
	text.resize(sizeFile + 1);
	reader->Read(&text[0], sizeFile);
	text[sizeFile] = '\0';

	Scanner scanner(text);
	try {
		while (scanner.HasNext()) {
			Token& tok = scanner.Next();
			if (tok.GetType() == Token::TK_EOF) //Eofの識別子が来たらファイルの調査終了
			{
				break;
			} else if (tok.GetType() == Token::TK_ID) {
				std::wstring element = tok.GetElement();
				if (element == L"SoundInfo") {
					tok = scanner.Next();
					if (tok.GetType() == Token::TK_NEWLINE)
						tok = scanner.Next();
					scanner.CheckType(tok, Token::TK_OPENC);


					ref_count_ptr<SoundInfo> info = new SoundInfo();
					while (scanner.HasNext()) {
						tok = scanner.Next();
						if (tok.GetType() == Token::TK_CLOSEC)
							break;
						if (tok.GetType() != Token::TK_ID)
							continue;

						element = tok.GetElement();
						if (element == L"name") {
							scanner.CheckType(scanner.Next(), Token::TK_EQUAL);
							tok = scanner.Next();
							info->name_ = tok.GetString();
						}
						if (element == L"title") {
							scanner.CheckType(scanner.Next(), Token::TK_EQUAL);
							tok = scanner.Next();
							info->title_ = tok.GetString();
						}
						if (element == L"loop_start_time") {
							scanner.CheckType(scanner.Next(), Token::TK_EQUAL);
							tok = scanner.Next();
							info->timeLoopStart_ = tok.GetReal();
						}
						if (element == L"loop_end_time") {
							scanner.CheckType(scanner.Next(), Token::TK_EQUAL);
							tok = scanner.Next();
							info->timeLoopEnd_ = tok.GetReal();
						}
					}

					if (!info->name_.empty()) {
						Lock lock(lock_);
						const auto name = PathProperty::GetFileName(info->name_);
						mapInfo_[name] = info;
						std::wstring log = StringUtility::Format(L"音声情報設定:path[%s] title[%s] start[%.3f] end[%.3f]",
							name.c_str(), info->GetTitle().c_str(), info->GetLoopStartTime(), info->GetLoopEndTime());
						Logger::WriteTop(log);
					}
				}
			}
		}

		res = true;
	} catch (gstd::wexception& e) {
		int line = scanner.GetCurrentLine();
		std::wstring log = StringUtility::Format(L"音声情報読み込み失敗:path[%s] line[%d] msg[%s]",
			path.c_str(), line, e.what());
		Logger::WriteTop(log);
	}

	return res;
}

SoundInfoPanel::SoundInfoPanel()
{
	timeLastUpdate_ = 0;
	timeUpdateInterval_ = 500;
}
bool SoundInfoPanel::_AddedLogger(HWND hTab)
{
	Create(hTab);

	gstd::WListView::Style styleListView;
	styleListView.SetStyle(WS_CHILD | WS_VISIBLE | LVS_REPORT | LVS_SHOWSELALWAYS | LVS_SINGLESEL | LVS_NOSORTHEADER);
	styleListView.SetStyleEx(WS_EX_CLIENTEDGE);
	styleListView.SetListViewStyleEx(LVS_EX_FULLROWSELECT | LVS_EX_GRIDLINES);
	wndListView_.Create(hWnd_, styleListView);

	wndListView_.AddColumn(64, ROW_ADDRESS, L"Address");
	wndListView_.AddColumn(96, ROW_FILENAME, L"Name");
	wndListView_.AddColumn(48, ROW_FULLPATH, L"Path");
	wndListView_.AddColumn(32, ROW_COUNT_REFFRENCE, L"Ref");

	return true;
}
void SoundInfoPanel::LocateParts()
{
	int wx = GetClientX();
	int wy = GetClientY();
	int wWidth = GetClientWidth();
	int wHeight = GetClientHeight();

	wndListView_.SetBounds(wx, wy, wWidth, wHeight);
}
void SoundInfoPanel::Update(DirectSoundManager* soundManager)
{
	if (!IsWindowVisible())
		return;
	int time = timeGetTime();
	if (abs(time - timeLastUpdate_) < timeUpdateInterval_)
		return;
	timeLastUpdate_ = time;

	//クリティカルセクション内で、ウィンドウにメッセージを送ると
	//ロックする可能性があるので、表示する情報のみをコピーする
	std::list<Info> listInfo;
	{
		Lock lock(soundManager->GetLock());
		std::map<std::wstring, std::list<gstd::ref_count_ptr<SoundPlayer>>>& mapPlayer = soundManager->mapPlayer_;
		std::map<std::wstring, std::list<gstd::ref_count_ptr<SoundPlayer>>>::iterator itrNameMap;
		for (itrNameMap = mapPlayer.begin(); itrNameMap != mapPlayer.end(); itrNameMap++) {
			std::wstring path = itrNameMap->first;
			std::list<gstd::ref_count_ptr<SoundPlayer>>& listPlayer = itrNameMap->second;
			std::list<gstd::ref_count_ptr<SoundPlayer>>::iterator itrPlayer;
			for (itrPlayer = listPlayer.begin(); itrPlayer != listPlayer.end(); itrPlayer++) {
				SoundPlayer* player = (*itrPlayer).GetPointer();
				if (player == NULL)
					continue;

				void* address = player;
				Info info;
				info.address = address;
				info.path = path;
				info.countRef = (*itrPlayer).GetReferenceCount();
				listInfo.push_back(info);
			}
		}
	}

	std::set<std::wstring> setKey;
	std::list<Info>::iterator itrInfo;
	for (itrInfo = listInfo.begin(); itrInfo != listInfo.end(); itrInfo++) {
		Info& info = *itrInfo;
		void* address = info.address;
		std::wstring path = info.path;
		int countRef = info.countRef;
		std::wstring key = StringUtility::Format(L"%p", address);
		int index = wndListView_.GetIndexInColumn(key, ROW_ADDRESS);
		if (index == -1) {
			index = wndListView_.GetRowCount();
			wndListView_.SetText(index, ROW_ADDRESS, key);
		}

		wndListView_.SetText(index, ROW_FILENAME, PathProperty::GetFileName(path));
		wndListView_.SetText(index, ROW_FULLPATH, path);
		wndListView_.SetText(index, ROW_COUNT_REFFRENCE, StringUtility::Format(L"%d", countRef));

		setKey.insert(key);
	}

	for (int iRow = 0; iRow < wndListView_.GetRowCount();) {
		std::wstring key = wndListView_.GetText(iRow, ROW_ADDRESS);
		if (setKey.find(key) != setKey.end())
			iRow++;
		else
			wndListView_.DeleteRow(iRow);
	}
}
