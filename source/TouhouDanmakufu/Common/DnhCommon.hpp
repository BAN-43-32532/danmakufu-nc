#ifndef __TOUHOUDANMAKUFU_DNHCOMMON__
#define __TOUHOUDANMAKUFU_DNHCOMMON__

#include "DnhConstant.hpp"
import dnc.engine.config;

import dnc.engine.stg.library;
import dnc.engine.stg.records;
using engine::stg::ScriptInformation;
using engine::stg::ReplayInformation;
using engine::stg::ReplayInformationManager;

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
