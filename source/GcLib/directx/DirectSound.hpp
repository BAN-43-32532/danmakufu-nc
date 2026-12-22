#ifndef __DIRECTX_DIRECTSOUND__
#define __DIRECTX_DIRECTSOUND__
#include "DxConstant.hpp"
namespace gstd {struct EngineServices;}

import dnc.engine.runtime.sound;
namespace directx {
struct AudioSession;
using SoundPlayer=engine::runtime::SoundPlayerState;
struct SoundDivision {enum {DIVISION_BGM,DIVISION_SE,DIVISION_VOICE};};
class DirectSoundManager {
public:
 virtual ~DirectSoundManager();
 static DirectSoundManager* GetBase() { return thisBase_; }
 bool Initialize(HWND, bool silent = false, gstd::EngineServices* services = nullptr);
 void Clear();
 void Update();
 std::pair<uint64_t,uint64_t> voice_counts() const;
 std::shared_ptr<SoundPlayer> GetPlayer(std::wstring path,bool createAlways=false);
 bool AddSoundInfoFromFile(std::wstring path);
 void SetFadeDeleteAll();
 engine::runtime::SoundCatalog* catalog(){return catalog_.get();}
private:
 static DirectSoundManager* thisBase_;
 std::shared_ptr<AudioSession> session_;
 std::unique_ptr<engine::runtime::SoundCatalog> catalog_;
};
}
#endif
