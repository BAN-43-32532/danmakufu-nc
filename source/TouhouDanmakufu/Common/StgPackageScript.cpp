#include "StgPackageScript.hpp"
import std;
#include "StgPackageController.hpp"
#include "StgSystem.hpp"

/**********************************************************
//StgPackageScriptManager
**********************************************************/
StgPackageScriptManager::StgPackageScriptManager(StgSystemController* controller)
{
	systemController_ = controller;
	objectManager_ = new DxScriptObjectManager();
}
StgPackageScriptManager::~StgPackageScriptManager()
{
}
void StgPackageScriptManager::Work()
{
	if (!IsError()) StgControlScriptManager::Work();
	if (IsError()) return systemController_->GetSystemInformation()->SetError(LoadError());
	objectManager_->WorkObject();
}
void StgPackageScriptManager::Render()
{
	objectManager_->RenderObject();
}
ref_count_ptr<ManagedScript> StgPackageScriptManager::Create(int type)
{
	ref_count_ptr<ManagedScript> res;
	switch (type) {
	case StgPackageScript::TYPE_PACKAGE_MAIN:
		res = new StgPackageScript(systemController_->GetPackageController());
		break;
	}

	if (res != NULL) {
		res->SetObjectManager(objectManager_);
		res->SetScriptManager(this);
	}

	return res;
}

/**********************************************************
//StgPackageScript
**********************************************************/
struct StgPackagePorts {
 using EPathProperty=::EPathProperty;
 using ErrorUtility=::ErrorUtility;
 using FileReader=::FileReader;
 using PathProperty=::PathProperty;
 using ReplayInformation=::ReplayInformation;
 using ScriptInformation=::ScriptInformation;
 using StgPackageController=::StgPackageController;
 using StgPackageInformation=::StgPackageInformation;
 using StgStageController=::StgStageController;
 using StgStageInformation=::StgStageInformation;
 using StgStageScript=::StgStageScript;
 using StgStageScriptManager=::StgStageScriptManager;
 using StgStageStartData=::StgStageStartData;
 using StgSystemController=::StgSystemController;
 using StgSystemInformation=::StgSystemInformation;

 template<class T> using Ref=gstd::ref_count_ptr<T>;
 template<class T> using Local=typename gstd::ref_count_ptr<T>::unsync;
 template<class T> using Weak=typename gstd::ref_count_weak_ptr<T>::unsync;
 template<class T> static T* make(auto&&... args){return new T(std::forward<decltype(args)>(args)...);}
};
StgPackageScript::StgPackageScript(StgPackageController* packageController)
	: StgControlScript(packageController ? packageController->GetSystemController() : nullptr)
{
  static constexpr auto stgPackageFunctions=StgPackageScript::package_functions();
  _AddFunction<stgPackageFunctions>();
  _AddFunction<engine::script::stg_package_constants>();

	typeScript_ = TYPE_PACKAGE_MAIN;
	packageController_ = packageController;
}
bool StgPackageScript::_CheckNextStageExists()
{
	ref_count_ptr<StgPackageInformation> infoPackage = packageController_->GetPackageInformation();
	ref_count_ptr<StgStageStartData> nextStageData = infoPackage->GetNextStageData();
	if (nextStageData == NULL)
		{ RaiseError(L"not initialized stage data"); return false; }
		return true;
}

