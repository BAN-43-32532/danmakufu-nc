#ifndef __DIRECTX_DIRECTSOUND__
#define __DIRECTX_DIRECTSOUND__
#include "DxConstant.hpp"
namespace gstd {struct EngineServices;}

namespace directx {
struct AudioSession;
struct SoundVoice;
class SoundPlayer;
class SoundDivision;
class SoundInfo;

class DirectSoundManager {
public:
	virtual ~DirectSoundManager();
	static DirectSoundManager* GetBase() { return thisBase_; }
	bool Initialize(HWND, bool silent = false, gstd::EngineServices* services = nullptr);
	void Clear();
	void Update();
	std::pair<uint64_t, uint64_t> voice_counts() const;
	gstd::CriticalSection& GetLock() { return lock_; }
	gstd::ref_count_ptr<SoundPlayer> GetPlayer(std::wstring path, bool createAlways = false);
	gstd::ref_count_ptr<SoundDivision> CreateSoundDivision(int index);
	gstd::ref_count_ptr<SoundDivision> GetSoundDivision(int index);
	gstd::ref_count_ptr<SoundInfo> GetSoundInfo(std::wstring path);
	bool AddSoundInfoFromFile(std::wstring path);
	std::vector<gstd::ref_count_ptr<SoundInfo>> GetSoundInfoList();
	void SetFadeDeleteAll();

private:
	static DirectSoundManager* thisBase_;
	std::shared_ptr<AudioSession> session_;
	gstd::CriticalSection lock_;
	std::map<std::wstring, std::list<gstd::ref_count_ptr<SoundPlayer>>> mapPlayer_;
	std::map<int, gstd::ref_count_ptr<SoundDivision>> mapDivision_;
	std::map<std::wstring, gstd::ref_count_ptr<SoundInfo>> mapInfo_;
};

class SoundDivision {
	friend DirectSoundManager;
	friend SoundPlayer;
public:
	enum { DIVISION_BGM, DIVISION_SE, DIVISION_VOICE };
	void SetVolumeRate(double rate);
	double GetVolumeRate() { return rateVolume_; }

private:
	std::weak_ptr<AudioSession> session_;
	int index_{};
	double rateVolume_{100};
};

class SoundPlayer {
	friend DirectSoundManager;
	friend class DxSoundObject;
public:
	class PlayStyle;
	enum { FADE_DEFAULT = 20 };
	explicit SoundPlayer(std::unique_ptr<SoundVoice> voice, std::wstring path);
	~SoundPlayer();
	std::wstring GetPath() { return path_; }
	void SetSoundDivision(gstd::ref_count_ptr<SoundDivision> div);
	void SetSoundDivision(int index);
	bool Play();
	bool Play(PlayStyle& style);
	bool Stop();
	bool IsPlaying();
	bool Seek(double time);
	bool SetVolumeRate(double rate);
	bool SetPanRate(double rate);
	double GetVolumeRate();
	void SetFade(double rate);
	void SetFadeDelete(double rate);
	void SetAutoDelete(bool enabled = true);
	double GetFadeVolumeRate();
	void Delete();
	WAVEFORMATEX GetWaveFormat();

private:
	std::unique_ptr<SoundVoice> voice_;
	std::wstring path_;
	uint64_t fileBytes_{};
	std::atomic_bool deleted_{false};
	std::atomic_bool play_error_logged_{false};
	std::atomic_int owners_{};
	std::atomic_bool reusable_{true};
};

class SoundPlayer::PlayStyle {
public:
	PlayStyle() = default;
	void SetLoopEnable(bool bLoop) { bLoop_ = bLoop; }
	bool IsLoopEnable() { return bLoop_; }
	void SetLoopStartTime(double time) { timeLoopStart_ = time; }
	double GetLoopStartTime() { return timeLoopStart_; }
	void SetLoopEndTime(double time) { timeLoopEnd_ = time; }
	double GetLoopEndTime() { return timeLoopEnd_; }
	void SetStartTime(double time) { timeStart_ = time; }
	double GetStartTime() { return timeStart_; }
	bool IsRestart() { return bRestart_; }
	void SetRestart(bool b) { bRestart_ = b; }

private:
	bool bLoop_{};
	double timeLoopStart_{};
	double timeLoopEnd_{};
	double timeStart_{};
	bool bRestart_{};
};

class SoundInfo {
	friend DirectSoundManager;

public:
	SoundInfo() = default;
	virtual ~SoundInfo(){};
	std::wstring GetName() { return name_; }
	std::wstring GetTitle() { return title_; }
	double GetLoopStartTime() { return timeLoopStart_; }
	double GetLoopEndTime() { return timeLoopEnd_; }

private:
	std::wstring name_;
	std::wstring title_;
	double timeLoopStart_{};
	double timeLoopEnd_{};
};


 } // namespace directx
#endif
