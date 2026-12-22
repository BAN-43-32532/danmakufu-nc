#include "StgPackageController.hpp"
import std;
import dnc.engine.stg.controller;
#include "StgSystem.hpp"

void StgPackageController::Initialize()
{
    initialize(StgPackageScript::TYPE_PACKAGE_MAIN, [](auto const& path) {
        ELogger::WriteTop(StringUtility::Format(L"Package script: [%s]", PathProperty::ReduceModuleDirectory(path).c_str()));
    }, [] { return std::bit_cast<int>(timeGetTime()); });
}
void StgPackageController::RenderToTransitionTexture()
{
    auto manager = GetScriptManager();
    if (!manager) return;
	DirectGraphics* graphics = DirectGraphics::GetBase();
	TextureManager* textureManager = ETextureManager::GetInstance();
	ref_count_ptr<Texture> texture = textureManager->GetTexture(TextureManager::TARGET_TRANSITION);

	graphics->SetRenderTarget(texture);
	graphics->BeginScene(true);

	manager->Render();

	graphics->EndScene();
	graphics->SetRenderTarget(NULL);
}
