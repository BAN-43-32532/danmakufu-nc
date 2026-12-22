#include "StgControlScript.hpp"
import std;
#include "StgSystem.hpp"

/**********************************************************
//StgControlScriptManager
**********************************************************/

/**********************************************************
//StgControlScriptInformation
**********************************************************/
StgControlScriptInformation::StgControlScriptInformation()
{
	replayManager_ = std::make_unique<ReplayInformationManager>();
}
StgControlScriptInformation::~StgControlScriptInformation()
{
}
void StgControlScriptInformation::LoadFreePlayerList()
{
	std::wstring dir = EPathProperty::GetPlayerScriptRootDirectory();
	listFreePlayer_ = ScriptInformation::FindPlayerScriptInformationList(dir);

	//ソート
	ScriptInformation::SortPlayerList(listFreePlayer_);
}
void StgControlScriptInformation::LoadReplayInformation(std::wstring pathMainScript)
{
	replayManager_->UpdateInformationList(pathMainScript);
}

/**********************************************************
//StgControlScript
**********************************************************/
struct StgControlPorts {
 using DirectGraphics=::DirectGraphics;
 using DxScriptRenderObject=::DxScriptRenderObject;
 using EDirectInput=::EDirectInput;
 using EFpsController=::EFpsController;
 using ELogger=::ELogger;
 using EPathProperty=::EPathProperty;
 using ETextureManager=::ETextureManager;
 using ErrorUtility=::ErrorUtility;
 using File=::File;
 using KeyReplayManager=::KeyReplayManager;
 using PathProperty=::PathProperty;
 using RECT=::RECT;
 using RecordBuffer=::RecordBuffer;
 using ReplayInformation=::ReplayInformation;
 using ReplayInformationManager=::ReplayInformationManager;
 using ScriptCommonData=::ScriptCommonData;
 using ScriptCommonDataManager=::ScriptCommonDataManager;
 using ScriptInformation=::ScriptInformation;
 using StgControlScriptInformation=::StgControlScriptInformation;
 using StgPackageController=::StgPackageController;
 using StgPackageInformation=::StgPackageInformation;
 using StgStageController=::StgStageController;
 using StgStageInformation=::StgStageInformation;
 using StgSystemController=::StgSystemController;
 using StgSystemInformation=::StgSystemInformation;
 using Texture=::Texture;
 using TextureManager=::TextureManager;
 using VirtualKey=::VirtualKey;

 template<class T> using Ref=gstd::ref_count_ptr<T>;
 template<class T> using Local=typename gstd::ref_count_ptr<T>::unsync;
 template<class T> using Weak=typename gstd::ref_count_weak_ptr<T>::unsync;
 template<class T> static T* make(auto&&... args){return new T(std::forward<decltype(args)>(args)...);}
 static bool directory(File& file){return file.CreateDirectory();}
 static auto username(ReplayInformation& replay){return replay.user_name;}
 static auto fps(){return EFpsController::GetInstance();}
 static auto textures(){return ETextureManager::GetInstance();}
 static auto input(){return EDirectInput::GetInstance();}
 static auto ticks(){return timeGetTime();}
};
FileManager* stg_files(StgControlScript&){return FileManager::GetBase();}
StgControlScript::StgControlScript(StgSystemController* systemController)
{
	systemController_ = systemController;
	scriptManager_ = NULL;
  add_function<engine::script::stg_control_constants>();
  static constexpr auto stgControlFunctions=StgControlScript::control_functions();
  add_function<stgControlFunctions>();
  add_function<engine::script::stg_control_constants_tail>();

	bLoad_ = false;
	bEndScript_ = false;
	bAutoDeleteObject_ = false;

	if (!systemController) return; // Offline compilation only builds the binding registry.
	SetScriptEngineCache(systemController->GetScriptEngineCache());
	commonDataManager_ = systemController->GetCommonDataManager();
}
