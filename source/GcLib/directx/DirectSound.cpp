#include <cstdio>
#include "DirectSound.hpp"
import std;
#include "../gstd/Order.hpp"
#include "../Compatibility.hpp"
#include "../gstd/EngineServices.hpp"

using namespace gstd;
using namespace directx;
namespace audio = engine::audio;

namespace directx {
struct AudioSession {
	std::unique_ptr<audio::AudioSystem> fallback;
	audio::AudioSystem& system;
	bool silent;
	bool trace{};
	bool lifetime{GetEnvironmentVariableW(L"DNH_AUDIO_LIFETIME", nullptr, 0) > 0};
	uint64_t frame{1};
	long lastError{};
	std::vector<audio::VoiceActivity> activity;
	AudioSession(bool headless, audio::AudioSystem* borrowed)
		: fallback(borrowed ? nullptr : std::make_unique<audio::AudioSystem>(
			  headless ? audio::audio_output_mode::silent_virtual_clock : audio::audio_output_mode::auto_xaudio2)),
		  system(borrowed ? *borrowed : *fallback),
		  silent(headless), trace(headless && GetEnvironmentVariableW(L"DNH_AUDIO_TRACE", nullptr, 0) > 0) {}
};

struct SoundVoice {
	std::weak_ptr<AudioSession> owner;
	engine::VoiceHandle handle;
	~SoundVoice() {
		if (auto session = owner.lock())
			[[maybe_unused]] auto result = session->system.destroy_voice(handle);
	}
};

// Each call to GetFileReader opens a distinct cursor, including for archived entries.
} // namespace directx

DirectSoundManager* DirectSoundManager::thisBase_ = nullptr;
bool DirectSoundManager::Initialize(HWND, bool silent, EngineServices* services)
{
	if (thisBase_) return false;
	thisBase_ = this;
	session_ = std::make_unique<AudioSession>(silent, services ? &services->audio : nullptr);
	for (int i = 0; i < 3; ++i) CreateSoundDivision(i);
	return true;
}
DirectSoundManager::~DirectSoundManager()
{
	if (thisBase_ == this) thisBase_ = nullptr;
	if (session_) Clear();
	if (session_ && session_->lifetime) {
		auto& activity = session_->activity;
		session_->system.read_activity(activity);
		auto live = std::ranges::count_if(activity, [](auto const& v) { return v.generation != 0; });
		std::printf("audio_shutdown live=%lld\n", static_cast<long long>(live));
	}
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
	auto status = session_->system.output_status();
	return {status.voices_created, status.voices_played};
}
void DirectSoundManager::Update()
{
	auto& system = session_->system;
	if (session_->trace || session_->lifetime) ++session_->frame;
	if (session_->silent && !system.advance(1.0 / 60.0)) Logger::WriteError(L"Audio clock error");
	auto status = system.output_status();
	if (status.hresult != session_->lastError) {
		session_->lastError = status.hresult;
		Logger::WriteWarn(StringUtility::Format(L"XAudio2 HRESULT=0x%08X, silent=%d", status.hresult,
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
				if ((*player)->deleted_.load()) {
					retired.splice(retired.end(), players, player);
					continue;
				}
				auto handle = (*player)->voice_->handle;
				auto state = handle.index < activity.size() ? activity[handle.index] : audio::VoiceActivity{};
				if (!woo::keep_player(state.generation == handle.generation, state.auto_delete, state.playing))
					retired.splice(retired.end(), players, player);
			}
			if (it->second.empty()) it = mapPlayer_.erase(it);
			else ++it;
		}
	}
}
ref_count_ptr<SoundPlayer> DirectSoundManager::GetPlayer(std::wstring path, bool createAlways)
{
	if (path.empty()) return NULL;
	auto& system = session_->system;
	path = PathProperty::GetUnique(path);
	if (!createAlways) {
		Lock guard(lock_);
		if (auto it = mapPlayer_.find(path); it != mapPlayer_.end())
			for (auto& player : it->second)
				if (!player->deleted_.load() && system.sample_rate(player->voice_->handle)) return player;
	}
	auto source = EngineServices::OpenSource(*FileManager::GetBase(), path);
	if (!source || source->size() <= 64) {
		Logger::WriteWarn(ErrorUtility::GetFileNotFoundErrorMessage(path));
		return NULL;
	}
	auto const fileBytes = source->size();
	auto handle = system.create_voice(std::move(*source));
	if (!handle) {
		Logger::WriteError(L"Audio decode failed: " + PathProperty::ReduceModuleDirectory(path));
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
		if (owner->system.set_division_volume(static_cast<audio::division>(index_), rate))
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
	if (deleted_.load()) return false;
	auto s = voice_->owner.lock();
	if (!s) return false;
	audio::PlayParams p{style.GetStartTime(), style.IsLoopEnable(), style.GetLoopStartTime(),
		style.GetLoopEndTime()};
	auto snapshot = s->system.voice_snapshot(voice_->handle, false);
	if (!snapshot) {
		if (!play_error_logged_.exchange(true))
			Logger::WriteError(L"Audio play failed (invalid_handle): " + PathProperty::ReduceModuleDirectory(path_));
		return false;
	}
	p.resume_from_pause = style.IsRestart();
	p.retrigger_if_playing = woo::retrigger(fileBytes_, snapshot->stream);
	if (auto manager = DirectSoundManager::GetBase(); manager && !p.retrigger_if_playing) {
		auto info = manager->GetSoundInfo(path_);
		if (info != NULL) woo::apply_sound_info(p, info->GetLoopStartTime(), info->GetLoopEndTime());
	}
	auto& audio = s->system;
	woo::Order::mark(woo::Order::sound,p.retrigger_if_playing);
	auto before = s->trace ? audio.output_status().voices_played : 0;
	auto result = audio.play(voice_->handle, p);
	if (result)
		play_error_logged_.store(false, std::memory_order_relaxed);
	else if (!play_error_logged_.exchange(true))
		Logger::WriteError(StringUtility::Format(L"Audio play failed (error=%d): %s", int(result.error()), PathProperty::ReduceModuleDirectory(path_).c_str()));
	if (s->trace) std::printf("audio_event frame=%llu active=%d local=%d started=%llu file=%ls\n",
		s->frame, snapshot->playing, p.retrigger_if_playing, audio.output_status().voices_played - before,
		PathProperty::GetFileName(path_).c_str());
	return result.has_value();
}
WAVEFORMATEX SoundPlayer::GetWaveFormat()
{
	WAVEFORMATEX format{};
	if (auto s = voice_->owner.lock()) {
		auto snapshot = s->system.voice_snapshot(voice_->handle, false);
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
	if (!s) return false;
	auto const report = s->lifetime && IsPlaying();
	auto const stopped = s->system.stop(voice_->handle);
	if (report) std::printf("audio_stop frame=%llu deleted=%d playing=%d file=%ls\n",
		s->frame, deleted_.load(), IsPlaying(), PathProperty::GetFileName(path_).c_str());
	return stopped.has_value();
}
bool SoundPlayer::IsPlaying()
{
	auto s = voice_->owner.lock();
	return s && s->system.is_playing(voice_->handle);
}
bool SoundPlayer::Seek(double time)
{
	auto s = voice_->owner.lock();
	return s && s->system.seek(voice_->handle, time);
}
bool SoundPlayer::SetVolumeRate(double rate)
{
	auto s = voice_->owner.lock();
	return s && s->system.set_volume(voice_->handle, rate);
}
bool SoundPlayer::SetPanRate(double rate)
{
	auto s = voice_->owner.lock();
	return s && s->system.set_pan(voice_->handle, rate);
}
void SoundPlayer::SetSoundDivision(int index)
{
	if (index >= 0 && index <= SoundDivision::DIVISION_VOICE)
		if (auto s = voice_->owner.lock()) [[maybe_unused]] auto result = s->system.set_division(voice_->handle, static_cast<audio::division>(index));
}
void SoundPlayer::SetFade(double rate)
{
	if (auto s = voice_->owner.lock()) [[maybe_unused]] auto result = s->system.set_fade(voice_->handle, rate);
}
void SoundPlayer::SetFadeDelete(double rate)
{
	if (auto s = voice_->owner.lock()) [[maybe_unused]] auto result = s->system.set_fade_delete(voice_->handle, rate);
}
void SoundPlayer::SetAutoDelete(bool enabled)
{
	if (auto s = voice_->owner.lock()) [[maybe_unused]] auto result = s->system.set_auto_delete(voice_->handle, enabled);
}
void SoundPlayer::Delete() { deleted_.store(true); Stop(); }
double SoundPlayer::GetVolumeRate()
{
	auto s = voice_->owner.lock();
	return s ? s->system.volume(voice_->handle).value_or(0) : 0;
}
double SoundPlayer::GetFadeVolumeRate()
{
	auto s = voice_->owner.lock();
	return s ? s->system.fade_rate(voice_->handle).value_or(0) : 0;
}

bool DirectSoundManager::AddSoundInfoFromFile(std::wstring path)
{
	bool res = false;
	FileManager* fileManager = FileManager::GetBase();
	ref_count_ptr<FileReader> reader = fileManager->GetFileReader(path);
	if (reader == NULL || !reader->Open()) {
		Logger::WriteWarn(ErrorUtility::GetFileNotFoundErrorMessage(path));
		return false;
	}

	int sizeFile = reader->GetFileSize();
	if (sizeFile < 0) return false;
	std::vector<char> text(static_cast<size_t>(sizeFile) + 1);
	if (reader->Read(text.data(), sizeFile) != DWORD(sizeFile)) return false;

	Scanner scanner(text);
	while (scanner.HasNext()) {
		Token& tok = scanner.Next();
		if (tok.GetType() == Token::TK_EOF)
			break;

		if (tok.GetType() == Token::TK_ID) {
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

				if (!scanner.HasError() && !info->name_.empty()) {
					Lock lock(lock_);
					const auto name = PathProperty::GetFileName(info->name_);
					mapInfo_[name] = info;
					std::wstring log = StringUtility::Format(L"DirectSound: Sound information set. path[%s] title[%s] start[%.3f] end[%.3f]",
						PathProperty::ReduceModuleDirectory(name).c_str(), info->GetTitle().c_str(), info->GetLoopStartTime(), info->GetLoopEndTime());
					Logger::WriteTop(log);
				}
			}
		}
	}

		res = !scanner.HasError();
		if (!res) {
		int line = scanner.GetCurrentLine();
		std::wstring log = StringUtility::Format(L"DirectSound: Failed to load sound information. path[%s] line[%d] msg[%s]",
			PathProperty::ReduceModuleDirectory(path).c_str(), line, scanner.GetErrorMessage().c_str());
		Logger::WriteError(log);
	}

	return res;
}
