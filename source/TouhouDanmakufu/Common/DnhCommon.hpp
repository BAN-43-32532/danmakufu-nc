#ifndef __TOUHOUDANMAKUFU_DNHCOMMON__
#define __TOUHOUDANMAKUFU_DNHCOMMON__

#include "DnhConstant.hpp"
import dnc.engine.config;

/**********************************************************
//ScriptInformation
**********************************************************/
class ScriptInformation {
public:
	enum {
		TYPE_UNKNOWN,
		TYPE_PLAYER,
		TYPE_SINGLE,
		TYPE_PLURAL,
		TYPE_STAGE,
		TYPE_PACKAGE,

		MAX_ID = 8,
	};
	const static std::wstring DEFAULT;
	class Sort;
	using PlayerListSort = Sort;

public:
	ScriptInformation() {}
	virtual ~ScriptInformation() {}
	int GetType() { return type_; }
	void SetType(int type) { type_ = type; }
	std::wstring GetArchivePath() { return pathArchive_; }
	void SetArchivePath(std::wstring path) { pathArchive_ = path; }
	std::wstring GetScriptPath() { return pathScript_; }
	void SetScriptPath(std::wstring path) { pathScript_ = path; }

	std::wstring GetID() { return id_; }
	void SetID(std::wstring id) { id_ = id; }
	std::wstring GetTitle() { return title_; }
	void SetTitle(std::wstring title) { title_ = title; }
	std::wstring GetText() { return text_; }
	void SetText(std::wstring text) { text_ = text; }
	std::wstring GetImagePath() { return pathImage_; }
	void SetImagePath(std::wstring path) { pathImage_ = path; }
	std::wstring GetSystemPath() { return pathSystem_; }
	void SetSystemPath(std::wstring path) { pathSystem_ = path; }
	std::wstring GetBackgroundPath() { return pathBackground_; }
	void SetBackgroundPath(std::wstring path) { pathBackground_ = path; }
	std::wstring GetBgmPath() { return pathBGM_; }
	void SetBgmPath(std::wstring path) { pathBGM_ = path; }
	std::vector<std::wstring> GetPlayerList() { return listPlayer_; }
	void SetPlayerList(std::vector<std::wstring> list) { listPlayer_ = list; }

	std::wstring GetReplayName() { return replayName_; }
	void SetReplayName(std::wstring name) { replayName_ = name; }

	std::vector<ref_count_ptr<ScriptInformation>> CreatePlayerScriptInformationList();

public:
	static ref_count_ptr<ScriptInformation> CreateScriptInformation(std::wstring pathScript, bool bNeedHeader = true, std::wstring* error = nullptr);
	static ref_count_ptr<ScriptInformation> CreateScriptInformation(std::wstring pathScript, std::wstring pathArchive, std::string source, bool bNeedHeader = true, std::wstring* error = nullptr);

	static std::vector<ref_count_ptr<ScriptInformation>> CreateScriptInformationList(std::wstring path, bool bNeedHeader = true);
	static std::vector<ref_count_ptr<ScriptInformation>> FindPlayerScriptInformationList(std::wstring dir);
	static void SortPlayerList(std::vector<ref_count_ptr<ScriptInformation>>& players);
	static bool IsExcludeExtention(std::wstring ext);

private:
	int type_{};
	std::wstring pathArchive_;
	std::wstring pathScript_;

	std::wstring id_;
	std::wstring title_;
	std::wstring text_;
	std::wstring pathImage_;
	std::wstring pathSystem_;
	std::wstring pathBackground_;
	std::wstring pathBGM_;
	std::vector<std::wstring> listPlayer_;

	std::wstring replayName_;
};

class ScriptInformation::Sort {
public:
	BOOL operator()(const ref_count_ptr<ScriptInformation>& lf, const ref_count_ptr<ScriptInformation>& rf)
	{
        return CompareStringW(LOCALE_SYSTEM_DEFAULT, NORM_IGNORECASE,
            lf->pathScript_.c_str(), -1, rf->pathScript_.c_str(), -1) == CSTR_LESS_THAN;
    }
};

/**********************************************************
//ErrorDialog
**********************************************************/
class ErrorDialog {
	static inline HWND parent_{};
	HWND owner_;
public:
	static inline bool headless{};
	explicit ErrorDialog(HWND owner) : owner_(owner) {}
	static void SetParentWindowHandle(HWND parent) { parent_ = parent; }
	static void ShowErrorDialog(std::wstring msg) { ErrorDialog(parent_).ShowModal(std::move(msg)); }
	bool ShowModal(std::wstring msg);
};

/**********************************************************
//DnhConfiguration
**********************************************************/
class DnhConfiguration : public Singleton<DnhConfiguration>, public engine::config::Configuration {
 std::map<int,ref_count_ptr<VirtualKey>> mapKey_;
public:
 inline static std::string_view codepageOverride;
 DnhConfiguration();
 bool LoadConfigFile();
 bool SaveConfigFile(bool graphicsOnly=false);
 ref_count_ptr<VirtualKey> GetVirtualKey(int id);
};

#endif
