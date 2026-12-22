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
	
	long lastError{};
	std::vector<audio::VoiceActivity> activity;
	AudioSession(bool headless, audio::AudioSystem* borrowed)
		: fallback(borrowed ? nullptr : std::make_unique<audio::AudioSystem>(
			  headless ? audio::audio_output_mode::silent_virtual_clock : audio::audio_output_mode::auto_xaudio2)),
		  system(borrowed ? *borrowed : *fallback),
		  silent(headless), trace(headless && GetEnvironmentVariableW(L"DNH_AUDIO_TRACE", nullptr, 0) > 0) {}
};

} // namespace directx

DirectSoundManager* DirectSoundManager::thisBase_ = nullptr;
bool DirectSoundManager::Initialize(HWND, bool silent, EngineServices* services)
{
	if (thisBase_) return false;
	thisBase_ = this;
	session_ = std::make_unique<AudioSession>(silent, services ? &services->audio : nullptr);
	engine::runtime::SoundEvents events;
 events.lifetime=session_->lifetime;
 events.order.emplace([](bool local){woo::Order::mark(woo::Order::sound,local);});
 events.failure.emplace([](auto const& path,int code){
 Logger::WriteError(StringUtility::Format(L"Audio play failed (error=%d): %s",code,PathProperty::ReduceModuleDirectory(path).c_str()));});
 if(session_->trace||events.lifetime)events.trace.emplace([trace=session_->trace](auto const& path,engine::runtime::SoundEvents::Trace t){
 auto name=PathProperty::GetFileName(path);
 if(t.stop)std::printf("audio_stop frame=%llu deleted=%d playing=%d file=%ls\n",t.frame,t.local,t.active,name.c_str());
 else if(trace)std::printf("audio_event frame=%llu active=%d local=%d started=%llu file=%ls\n",t.frame,t.active,t.local,t.started,name.c_str());});
 catalog_=std::make_unique<engine::runtime::SoundCatalog>(session_->system,std::move(events));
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
	catalog_.reset(); session_.reset();
}
void DirectSoundManager::Clear()
{
 if(catalog_&&!catalog_->clear())Logger::WriteWarn(L"Audio stop failed.");
}
void DirectSoundManager::SetFadeDeleteAll(){if(!catalog_->fade_all()) Logger::WriteWarn(L"Audio fade failed.");}
auto DirectSoundManager::voice_counts() const -> std::pair<uint64_t, uint64_t>
{
	auto status = session_->system.output_status();
	return {status.voices_created, status.voices_played};
}
void DirectSoundManager::Update()
{
	auto& system = session_->system;
 if(!catalog_->update(session_->silent))Logger::WriteError(L"Audio clock error");
	auto status = system.output_status();
	if (status.hresult != session_->lastError) {
		session_->lastError = status.hresult;
		Logger::WriteWarn(StringUtility::Format(L"XAudio2 HRESULT=0x%08X, silent=%d", status.hresult,
			status.mode == audio::audio_output_mode::silent_virtual_clock));
	}
}
std::shared_ptr<SoundPlayer> DirectSoundManager::GetPlayer(std::wstring path,bool createAlways){
 if(path.empty()||!catalog_)return {};
 path=PathProperty::GetUnique(std::move(path));
 auto result=catalog_->acquire(path,createAlways,[&]{return EngineServices::OpenSource(*FileManager::GetBase(),path);});
 if(result)return std::move(*result);
 if(result.error()==engine::error::read_failed)Logger::WriteWarn(ErrorUtility::GetFileNotFoundErrorMessage(path));
 else Logger::WriteError(L"Audio decode failed: "+PathProperty::ReduceModuleDirectory(path));
 return {};
}
bool DirectSoundManager::AddSoundInfoFromFile(std::wstring path){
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

	auto res=catalog_->load_info(text,[](auto const& info){
 Logger::WriteTop(StringUtility::Format(L"DirectSound: Sound information set. path[%s] title[%s] start[%.3f] end[%.3f]",
 PathProperty::ReduceModuleDirectory(PathProperty::GetFileName(info.name_)).c_str(),info.title_.c_str(),info.timeLoopStart_,info.timeLoopEnd_));});
 if(!res)Logger::WriteError(StringUtility::Format(L"DirectSound: Failed to load sound information. path[%s] line[%d] msg[%s]",
 PathProperty::ReduceModuleDirectory(path).c_str(),res.error().first,res.error().second.c_str()));
 return res.has_value();
}
