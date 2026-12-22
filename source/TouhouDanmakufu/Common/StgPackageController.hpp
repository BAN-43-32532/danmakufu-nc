#ifndef __TOUHOUDANMAKUFU_DNHSTG_PACKAGECONTROLLER__
#define __TOUHOUDANMAKUFU_DNHSTG_PACKAGECONTROLLER__

#include "StgCommon.hpp"
import dnc.engine.stg.session;
#include "StgPackageScript.hpp"

import dnc.engine.stg.system;
class StgPackageController : public engine::stg::PackageController<StgSystemController,StgPackageScriptManager,StgPackageInformation> {
public:
    using PackageController::PackageController;
    void Initialize();
    void RenderToTransitionTexture();
};
#endif
