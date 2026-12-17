#ifndef __TOUHOUDANMAKUFU_DNHSTG_SHOT__
#define __TOUHOUDANMAKUFU_DNHSTG_SHOT__

#include "StgCommon.hpp"
#include "StgIntersection.hpp"
#include "WooMath.hpp"

class StgShotDataList;
class StgShotData;
class StgShotRenderer;
class LaserBase;
class StgStageScriptObjectManager;
struct ShotView;
struct ShotContact;
struct ShotExtras {
    using Schedule=engine::world::ShotReservations;
    engine::ecs::SparseSet<Schedule> pending;
    engine::ecs::SparseSet<std::vector<ref_count_ptr<StgIntersectionTarget>::unsync>> boxes;
    engine::ecs::SparseSet<ref_count_ptr<ShotContact>::unsync> contacts;
};
struct ShotContact : StgIntersectionObject {
    virtual void retire() {}
    virtual int GetObjectID()=0;
    virtual bool IsValidGraze()=0;
    virtual double GetPositionX()=0;
    virtual double GetPositionY()=0;
    virtual double GetDamage()=0;
    virtual bool IsSpellFactor()=0;
    virtual bool IsEraseShot()=0;
};
using StgShotObject=ShotContact;
/**********************************************************
//StgShotManager
**********************************************************/
class StgShotManager {
public:
	enum {
		DEL_TYPE_ALL,
		DEL_TYPE_SHOT,
		DEL_TYPE_CHILD,
		TO_TYPE_IMMEDIATE,
		TO_TYPE_FADE,
		TO_TYPE_ITEM,
	};

	enum {
		BIT_EV_DELETE_IMMEDIATE = 1,
		BIT_EV_DELETE_TO_ITEM,
		BIT_EV_DELETE_FADE,
		BIT_EV_DELETE_COUNT,
	};

public:
	StgShotManager(StgStageController* stageController);
	virtual ~StgShotManager();
	void Work();
	void Render(int targetPriority);
	void RegistIntersectionTarget();

	void AddShot(ref_count_ptr<LaserBase>::unsync obj);
    void AddShot(ShotView obj);

	StgShotDataList* GetPlayerShotDataList() { return listPlayerShotData_.GetPointer(); }
	StgShotDataList* GetEnemyShotDataList() { return listEnemyShotData_.GetPointer(); }

	bool LoadPlayerShotData(std::wstring path, bool bReload = false);
	bool LoadEnemyShotData(std::wstring path, bool bReload = false);

	RECT GetShotAutoDeleteClipRect();

	void DeleteInCircle(int typeDelete, int typeTo, int typeOnwer, int cx, int cy, double radius);
	std::vector<int> GetShotIdInCircle(int typeOnwer, int cx, int cy, int radius);
	int GetShotCount(int typeOnwer);
	int GetShotCountAll() { return listObj_.size(); }
	int delay_blend = DirectGraphics::MODE_BLEND_NONE;
	std::vector<bool> GetValidRenderPriorityList();

	void SetDeleteEventEnableByType(int type, bool bEnable);
	bool IsDeleteEventEnable(int bit);
	bool EventsEnabled() const {return listDeleteEventEnable_.any();}

protected:
	StgStageController* stageController_;
	ref_count_ptr<StgShotDataList>::unsync listPlayerShotData_;
	ref_count_ptr<StgShotDataList>::unsync listEnemyShotData_;
	struct Registration {int id;engine::world::Handle ticket;ref_count_ptr<LaserBase>::unsync laser;};
    std::vector<Registration> listObj_;

	std::bitset<BIT_EV_DELETE_COUNT> listDeleteEventEnable_;
};

/**********************************************************
//StgShotDataList
**********************************************************/
class StgShotDataList {
public:
	enum {
		RENDER_TYPE_COUNT = 6,
		RENDER_ALPHA = 0,
		RENDER_ADD_RGB,
		RENDER_ADD_ARGB,
		RENDER_MULTIPLY,
		RENDER_SUBTRACT,
		RENDER_INV_DESTRGB,
	};

public:
	StgShotDataList();
	virtual ~StgShotDataList();

	int GetTextureCount() { return listTexture_.size(); }
	ref_count_ptr<Texture> GetTexture(int index) { return listTexture_[index]; }
	ref_count_ptr<StgShotRenderer>::unsync GetRenderer(int index, int typeRender) { return listRenderer_[typeRender][index]; }
	std::vector<ref_count_ptr<StgShotRenderer>::unsync>* GetRendererList(int typeRender) { return &listRenderer_[typeRender]; }

	ref_count_ptr<StgShotData>::unsync GetData(int id) { return (id >= 0 && id < listData_.size()) ? listData_[id] : NULL; }

	bool AddShotDataList(std::wstring path, bool bReload);

private:
	void _ScanShot(std::vector<ref_count_ptr<StgShotData>::unsync>& listData, Scanner& scanner);
	void _ScanAnimation(ref_count_ptr<StgShotData>::unsync shotData, Scanner& scanner);
	std::vector<std::wstring> _GetArgumentList(Scanner& scanner);

	std::set<std::wstring> listReadPath_;
	std::vector<ref_count_ptr<Texture>> listTexture_;
	std::vector<std::vector<ref_count_ptr<StgShotRenderer>::unsync>> listRenderer_;
	std::vector<ref_count_ptr<StgShotData>::unsync> listData_;

	D3DCOLOR defaultDelayColor_;
};

class StgShotData {
	friend StgShotDataList;
	struct AnimationData {
		RECT rcSrc_;
		int frame_;
	};

public:
	StgShotData(StgShotDataList* listShotData);
	virtual ~StgShotData();

	int GetTextureIndex() { return indexTexture_; }
	int GetRenderType() { return typeRender_; }
	int GetDelayRenderType() { return typeDelayRender_; }
	RECT GetRect(int frame);
	RECT GetDelayRect() { return rcDelay_; }
	int GetAlpha() { return alpha_; }
	D3DCOLOR GetDelayColor() { return colorDelay_; }
	std::vector<DxCircle>* GetIntersectionCircleList() { return &listCol_; }
	double GetAngularVelocityMin() { return angularVelocityMin_; }
	double GetAngularVelocityMax() { return angularVelocityMax_; }
	bool IsFixedAngle() { return bFixedAngle_; }

	ref_count_ptr<Texture> GetTexture();
	StgShotRenderer* GetRenderer();
	StgShotRenderer* GetRenderer(int type);
	StgShotRenderer* GetRendererFromGraphicsBlendType(int blendType);
	static bool IsAlphaBlendValidType(int blendType);

private:
	StgShotDataList* listShotData_;
	int indexTexture_;
	int typeRender_;
	int typeDelayRender_;
	RECT rcSrc_;
	RECT rcDelay_;
	int alpha_;
	D3DCOLOR colorDelay_;
	std::vector<DxCircle> listCol_;

	std::vector<AnimationData> listAnime_;
	int totalAnimeFrame_;

	double angularVelocityMin_;
	double angularVelocityMax_;
	bool bFixedAngle_;
};

/**********************************************************
//StgShotRenderer
**********************************************************/
class StgShotRenderer : public RenderObjectTLX {
public:
	StgShotRenderer();
	virtual int GetVertexCount();
	virtual void Render();
	void AddVertex(VERTEX_TLX& vertex);
	void AddSquareVertex(VERTEX_TLX* listVertex);

private:
	int countRenderVertex_;
};

/**********************************************************
//LaserBase
**********************************************************/
class LaserBase : public DxScriptRenderObject, public StgMoveObject, public ShotContact {
 friend class StgStageScriptObjectManager;
public:
	enum {
		OWNER_PLAYER = 0,
		OWNER_ENEMY,
		OWNER_NULL,

		FRAME_FADEDELETE = 30,
		FRAME_FADEDELETE_LASER = 30,

		LIFE_SPELL_UNREGIST = 5,
		LIFE_SPELL_REGIST = 256 * 256 * 256,
	};
	class ReserveShotList;
	class ReserveShotListData;

public:
	LaserBase(StgStageController* stageController);
    int GetObjectID() override{return idObject_;}
    double GetPositionX() override{return MotionState::GetPositionX();}
    double GetPositionY() override{return MotionState::GetPositionY();}
	virtual ~LaserBase();

	virtual void Work();
	virtual void Render() {} //一括で描画するためオブジェクト管理での描画はしない
	virtual void Activate() {}
	virtual void RenderOnShotManager(engine::math::Mat4& mat) {}
	double cssn(double s, double ang);
	virtual void Intersect(ref_count_ptr<StgIntersectionTarget>::unsync ownTarget, ref_count_ptr<StgIntersectionTarget>::unsync otherTarget);
	virtual void ClearShotObject() { ClearIntersectionRelativeTarget(); }
	virtual void RegistIntersectionTarget() = 0;

  woo::Vec3 GetPosition() override {
    if (!Bound()) return position_;
    return {static_cast<float>(GetPositionX()),static_cast<float>(GetPositionY()),position_.z};
  }
	virtual void SetX(double x)
	{
		SetPositionX(x);
		DxScriptRenderObject::SetX(x);
	}
	virtual void SetY(double y)
	{
		SetPositionY(y);
		DxScriptRenderObject::SetY(y);
	}
	virtual void SetColor(int r, int g, int b);
	virtual void SetAlpha(int alpha);
	virtual void SetRenderState() {}

	ref_count_ptr<LaserBase>::unsync GetOwnObject();
	int GetShotDataID() { return idShotData_; }
	virtual void SetShotDataID(int id) { idShotData_ = id; }
	int GetOwnerType() { return typeOwner_; }
	void SetOwnerType(int type) { typeOwner_ = type; }

	bool IsValidGraze() { return frameGrazeInvalid_ <= 0; }
	int GetDelay() { return delay_; }
	void SetDelay(int delay) { delay_ = delay; }
	int GetSourceBlendType() { return typeSourceBrend_; }
	void SetSourceBlendType(int type) { typeSourceBrend_ = type; }
	double GetLife() { return life_; }
	void SetLife(double life) { life_ = life; }
	double GetDamage() { return damage_; }
	void SetDamage(double damage) { damage_ = damage; }
	virtual void SetFadeDelete()
	{
		if (frameFadeDelete_ < 0)
			frameFadeDelete_ = FRAME_FADEDELETE;
	}
	bool IsAutoDelete() { return bAutoDelete_; }
	void SetAutoDelete(bool b) { bAutoDelete_ = b; }
	void SetAutoDeleteFrame(int frame) { frameAutoDelete_ = frame; }
	bool IsEraseShot() { return bEraseShot_; }
	void SetEraseShot(bool bErase) { bEraseShot_ = bErase; }
	bool IsSpellFactor() { return bSpellFactor_; }
	void SetSpellFactor(bool bSpell) { bSpellFactor_ = bSpell; }
	void SetUserIntersectionMode(bool b) { bUserIntersectionMode_ = b; }
	void SetIntersectionEnable(bool b) { bIntersectionEnable_ = b; }
	void SetItemChangeEnable(bool b) { bChangeItemEnable_ = b; }

	virtual void DeleteImmediate();
	virtual void ConvertToItem();
	void AddShot(int frame, int idShot, int radius, int angle);

protected:
	StgStageController* stageController_;

	int frameWork_;
	int idShotData_;
	int typeOwner_;

	D3DCOLOR color_;
	int delay_; //遅延時間
	int typeSourceBrend_; //遅延時間ブレンド種別
	int frameGrazeInvalid_; //かすり無効フレーム
	int frameFadeDelete_;
	double damage_;
	double life_; //貫通力
	bool bAutoDelete_;
	bool bEraseShot_; //弾削除機能
	bool bSpellFactor_; //スペル付加
	int frameAutoDelete_; //自動削除フレーム
	StgComponent<ReserveShotList> reservations_;

	bool bUserIntersectionMode_; //ユーザ定義あたり判定モード
	bool bIntersectionEnable_;
	bool bChangeItemEnable_;

	StgShotData* _GetShotData();
	void _SetVertexPosition(VERTEX_TLX& vertex, float x, float y, float z = 1.0f, float w = 1.0f);
	void _SetVertexUV(VERTEX_TLX& vertex, float u, float v);
	void _SetVertexColorARGB(VERTEX_TLX& vertex, D3DCOLOR color);
	virtual void _DeleteInLife();
	virtual void _DeleteInAutoClip();
	virtual void _DeleteInFadeDelete();
	virtual void _DeleteInAutoDeleteFrame();
	virtual void _Move();
	void _AddReservedShotWork();
	virtual void _AddReservedShot(ShotView obj, ReserveShotListData* data);
	virtual void _ConvertToItemAndSendEvent() {}
	virtual void _SendDeleteEvent(int bit);
};

class LaserBase::ReserveShotListData {
	friend ReserveShotList;

public:
	ReserveShotListData()
	{
		idShot_ = DxScript::ID_INVALID;
		radius_ = 0;
		angle_ = 0;
	}
	virtual ~ReserveShotListData() {}
	int GetShotID() { return idShot_; }
	double GetRadius() { return radius_; }
	double GetAngle() { return angle_; }

private:
	int idShot_; //対象ID
	double radius_; //出現位置距離
	double angle_; //出現位置角度
};

class LaserBase::ReserveShotList {
public:
	class ListElement {
		std::list<ReserveShotListData> list_;

	public:
		ListElement() {}
		virtual ~ListElement() {}
		void Add(ReserveShotListData& data) { list_.push_back(data); }
		std::list<ReserveShotListData>* GetDataList() { return &list_; }
	};

public:
	ReserveShotList() { frame_ = 0; }
	virtual ~ReserveShotList() {}
	ref_count_ptr<ListElement>::unsync GetNextFrameData();
	void AddData(int frame, int idShot, int radius, int angle);
	void Clear(StgStageController* stageController);

private:
	int frame_;
	std::map<int, ref_count_ptr<ListElement>::unsync> mapData_;
};

/**********************************************************
*/
// Non-owning access for the duration of one operation. No address into a
// resizable column is kept across a script callback.
struct ShotView {
    using Columns=engine::world::ShotColumns<woo::Vec3,gstd::ref_count_ptr<Shader>>;
    StgStageScriptObjectManager* objects;
    StgStageController* stageController_;
    int idObject_;
    unsigned row;
    Columns& data;
    LaserBase* laser{};
    ShotView(StgStageScriptObjectManager& manager,int id);
    auto operator->(){return this;}
    bool valid() const;
    bool IsDeleted() const;
    bool IsActive() const;
    int GetObjectID() const{return idObject_;}
    int GetRenderPriorityI();
    MotionState* motion();
    double GetPositionX(){return motion()->GetPositionX();}
    double GetPositionY(){return motion()->GetPositionY();}
    double GetDirectionAngle(){return motion()->GetDirectionAngle();}
    void SetX(double x){if(laser)laser->SetX(x);else motion()->SetPositionX(x);}
    void SetY(double y){if(laser)laser->SetY(y);else motion()->SetPositionY(y);}
    void Activate(){if(laser)laser->Activate();}
    void RegisterTarget(StgIntersectionTarget* target);
    void ClearShotObject();
    void RegistIntersectionTarget();
    void RenderOnShotManager(engine::math::Mat4& mat);
    void Intersect(ref_count_ptr<StgIntersectionTarget>::unsync ownTarget, ref_count_ptr<StgIntersectionTarget>::unsync otherTarget);
    auto GetIntersectionTargetList()->std::vector<ref_count_ptr<StgIntersectionTarget>::unsync>;
    void SetShotDataID(int id);
    void AddShot(int frame,int id,int radius,int angle);
    void SetFadeDelete(){
        if(laser)laser->SetFadeDelete();
        else if(data.fade[row]<0)data.fade[row]=LaserBase::FRAME_FADEDELETE;
    }
    void ConvertToItem();
    void DeleteImmediate();
    void check_end(bool clock);
    void Work();
    void _SendDeleteEvent(int bit);
    void _ConvertToItemAndSendEvent();
    StgShotData* _GetShotData();
    void _AddIntersectionRelativeTarget();
    void _AddReservedShotWork();
    int GetOwnerType() const{return laser?laser->GetOwnerType():data.side[row];}
    void SetOwnerType(int v){if(laser)laser->SetOwnerType(v);else data.side[row]=v;}
    int GetDelay() const{return laser?laser->GetDelay():data.delay[row];}
    void SetDelay(int v){if(laser)laser->SetDelay(v);else data.delay[row]=v;}
    int GetSourceBlendType() const{return laser?laser->GetSourceBlendType():data.source_blend[row];}
    void SetSourceBlendType(int v){if(laser)laser->SetSourceBlendType(v);else data.source_blend[row]=v;}
    double GetLife() const{return laser?laser->GetLife():data.life[row];}
    void SetLife(double v){if(laser)laser->SetLife(v);else data.life[row]=v;}
    double GetDamage() const{return laser?laser->GetDamage():data.damage[row];}
    void SetDamage(double v){if(laser)laser->SetDamage(v);else data.damage[row]=v;}
    int GetShotDataID() const{return laser?laser->GetShotDataID():data.image[row];}
    bool IsEraseShot() const{return laser?laser->IsEraseShot():data.rules[row].erase;}
    void SetEraseShot(bool v){if(laser)laser->SetEraseShot(v);else data.rules[row].erase=v;}
    bool IsSpellFactor() const{return laser?laser->IsSpellFactor():data.rules[row].spell;}
    void SetSpellFactor(bool v){if(laser)laser->SetSpellFactor(v);else data.rules[row].spell=v;}
    bool IsAutoDelete() const{return laser?laser->IsAutoDelete():data.rules[row].clip;}
    void SetAutoDelete(bool v){if(laser)laser->SetAutoDelete(v);else data.rules[row].clip=v;}
    void SetUserIntersectionMode(bool v){if(laser)laser->SetUserIntersectionMode(v);else data.rules[row].custom=v;}
    void SetIntersectionEnable(bool v){if(laser)laser->SetIntersectionEnable(v);else data.rules[row].collision=v;}
    void SetItemChangeEnable(bool v){if(laser)laser->SetItemChangeEnable(v);else data.rules[row].convert=v;}
    void SetAutoDeleteFrame(int n){if(laser)laser->SetAutoDeleteFrame(n);else data.expiry[row]=n;}
};
/*
**********************************************************/
class StgLaserObject : public LaserBase {
public:
	StgLaserObject(StgStageController* stageController);
	virtual void ClearShotObject();
	virtual void Intersect(ref_count_ptr<StgIntersectionTarget>::unsync ownTarget, ref_count_ptr<StgIntersectionTarget>::unsync otherTarget);

	int GetLength() { return length_; }
	void SetLength(int length);
	int GetRenderWidth() { return widthRender_; }
	void SetRenderWidth(int width);
	int GetIntersectionWidth() { return widthIntersection_; }
	void SetIntersectionWidth(int width) { widthIntersection_ = width; }
	void SetInvalidLength(int start, int end)
	{
		invalidLengthStart_ = start;
		invalidLengthEnd_ = end;
	}
	void SetGrazeInvalidFrame(int frame) { frameGrazeInvalidStart_ = frame; }
	void SetItemDistance(double dist) { itemDistance_ = dist; }

protected:
	void _AddIntersectionRelativeTarget();
	int length_;
	int widthRender_;
	int widthIntersection_;
	int invalidLengthStart_;
	int invalidLengthEnd_;
	int frameGrazeInvalidStart_;
	double itemDistance_;
};

/**********************************************************
//StgLooseLaserObject(射出型レーザー)
**********************************************************/
class StgLooseLaserObject : public StgLaserObject {
public:
	StgLooseLaserObject(StgStageController* stageController);
	virtual void Work();
	virtual void RenderOnShotManager(engine::math::Mat4& mat);

	virtual void RegistIntersectionTarget();
	virtual std::vector<ref_count_ptr<StgIntersectionTarget>::unsync> GetIntersectionTargetList();
	virtual void SetX(double x)
	{
		LaserBase::SetX(x);
		posXE_ = x;
	}
	virtual void SetY(double y)
	{
		LaserBase::SetY(y);
		posYE_ = y;
	}

protected:
	virtual void _DeleteInAutoClip();
	virtual void _Move();
	virtual void _ConvertToItemAndSendEvent();

	double posXE_; //後方x
	double posYE_; //後方y
};

/**********************************************************
//StgStraightLaserObject(設置型レーザー)
**********************************************************/
class StgStraightLaserObject : public StgLaserObject {
public:
	StgStraightLaserObject(StgStageController* stageController);
	virtual void Work();
	virtual void RenderOnShotManager(engine::math::Mat4& mat);
	virtual void RegistIntersectionTarget();
	virtual std::vector<ref_count_ptr<StgIntersectionTarget>::unsync> GetIntersectionTargetList();

	double GetLaserAngle() { return angLaser_; }
	void SetLaserAngle(double angle) { angLaser_ = angle; }
	void SetFadeDelete()
	{
		if (frameFadeDelete_ < 0)
			frameFadeDelete_ = FRAME_FADEDELETE_LASER;
	}
	void SetSourceEnable(bool bEnable) { bUseSouce_ = bEnable; }

protected:
	virtual void _DeleteInAutoClip();
	virtual void _DeleteInAutoDeleteFrame();
	virtual void _AddReservedShot(ShotView obj, ReserveShotListData* data);
	virtual void _ConvertToItemAndSendEvent();

	double angLaser_;
	bool bUseSouce_;
	double scaleX_;
};

/**********************************************************
//StgCurveLaserObject(曲がる型レーザー)
**********************************************************/
class StgCurveLaserObject : public StgLaserObject {
protected:
	struct Position {
		double x;
		double y;
	};

public:
	StgCurveLaserObject(StgStageController* stageController);
	virtual void Work();
	virtual void RenderOnShotManager(engine::math::Mat4& mat);
	virtual void RegistIntersectionTarget();
	virtual std::vector<ref_count_ptr<StgIntersectionTarget>::unsync> GetIntersectionTargetList();
	void SetTipDecrement(double dec) { tipDecrement_ = dec; }

protected:
	std::list<Position> listPosition_;
	double tipDecrement_;

	virtual void _DeleteInAutoClip();
	virtual void _Move();
	virtual void _ConvertToItemAndSendEvent();
};

#endif
