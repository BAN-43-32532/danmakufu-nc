#ifndef __DIRECTX_DIRECTSOUND__
#define __DIRECTX_DIRECTSOUND__
#include "DxConstant.hpp"
#include <memory>

namespace directx {
struct AudioSession;
struct SoundVoice;
class SoundPlayer;
class SoundInfoPanel;
class SoundDivision;
class SoundInfo;

class DirectSoundManager {
	friend SoundInfoPanel;
public:
	virtual ~DirectSoundManager();
	static DirectSoundManager* GetBase() { return thisBase_; }
	bool Initialize(HWND, bool silent = false);
	void Clear();
	void Update();
	std::pair<uint64_t, uint64_t> voice_counts() const;
	gstd::CriticalSection& GetLock() { return lock_; }
	gstd::ref_count_ptr<SoundPlayer> GetPlayer(std::wstring path, bool createAlways = false);
	gstd::ref_count_ptr<SoundDivision> CreateSoundDivision(int index);
	gstd::ref_count_ptr<SoundDivision> GetSoundDivision(int index);
	gstd::ref_count_ptr<SoundInfo> GetSoundInfo(std::wstring path);
	void SetInfoPanel(gstd::ref_count_ptr<SoundInfoPanel> panel) { panelInfo_ = panel; }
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
	gstd::ref_count_ptr<SoundInfoPanel> panelInfo_;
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
	SoundInfo()
	{
		timeLoopStart_ = 0;
		timeLoopEnd_ = 0;
	}
	virtual ~SoundInfo(){};
	std::wstring GetName() { return name_; }
	std::wstring GetTitle() { return title_; }
	double GetLoopStartTime() { return timeLoopStart_; }
	double GetLoopEndTime() { return timeLoopEnd_; }

private:
	std::wstring name_;
	std::wstring title_;
	double timeLoopStart_;
	double timeLoopEnd_;
};

class SoundInfoPanel : public gstd::WindowLogger::Panel {
public:
	SoundInfoPanel();
	void SetUpdateInterval(int time) { timeUpdateInterval_ = time; }
	virtual void LocateParts();
	virtual void Update(DirectSoundManager* soundManager);

protected:
	struct Info {
		void* address;
		std::wstring path;
		int countRef;
	};
	enum {
		ROW_ADDRESS,
		ROW_FILENAME,
		ROW_FULLPATH,
		ROW_COUNT_REFFRENCE,
	};
	gstd::WListView wndListView_;
	int timeLastUpdate_;
	int timeUpdateInterval_;

	virtual bool _AddedLogger(HWND hTab);
};

 } // namespace directx
#endif
