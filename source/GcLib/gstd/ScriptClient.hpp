#ifndef __GSTD_SCRIPTCLIENT__
#define __GSTD_SCRIPTCLIENT__

#include "File.hpp"
#include "GstdConstant.hpp"
#include "GstdUtility.hpp"
#include "Logger.hpp"
#include "Script.hpp"
#include "Thread.hpp"
import dnc.engine.world;
import dnc.engine.script.client;
import dnc.engine.runtime.script_host;
import dnc.engine.script.host;

import dnc.engine.runtime.client;
namespace gstd {
using engine::runtime::ScriptCommonData;
using engine::runtime::ScriptCommonDataManager;
using engine::runtime::ScriptEngineData;
using engine::runtime::ScriptEngineCache;
using MersenneTwister = engine::runtime::ScriptRandom;
engine::runtime::ClientServices client_services();
class ScriptClientBase : public engine::runtime::ScriptClientBase {
public:
 explicit ScriptClientBase(engine::script::DialectProfile profile={}):engine::runtime::ScriptClientBase(client_services(),profile){}
};
}
#endif
