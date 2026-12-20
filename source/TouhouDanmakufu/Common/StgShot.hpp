#ifndef __TOUHOUDANMAKUFU_DNHSTG_SHOT__
#define __TOUHOUDANMAKUFU_DNHSTG_SHOT__

#include "StgCommon.hpp"
#include "StgIntersection.hpp"
#include "WooMath.hpp"

class StgShotDataList;
class StgShotData;
class StgShotRenderer;
class StgStageScriptObjectManager;
struct ShotView;
struct ShotContact;
struct ShotExtras {
    engine::ecs::SparseSet<engine::world::CurveHistory> curves;
    using Schedule=engine::world::ShotReservations;
    engine::ecs::SparseSet<Schedule> pending;
    engine::world::RetiredShots retired;
    engine::ecs::SparseSet<IntersectionState> records;
    engine::ecs::SparseSet<std::vector<ref_count_ptr<StgIntersectionTarget>::unsync>> boxes;
    engine::ecs::SparseSet<ref_count_ptr<ShotContact>::unsync> contacts;
};
struct ShotContact : StgIntersectionObject {
    static auto GrazePayload(gstd::ScriptClientBase& script,auto const& contacts){
        std::vector<double> ids;std::vector<gstd::value> positions;
        for(auto const& contact:contacts){
            double xy[]{contact->GetPositionX(),contact->GetPositionY()};
            ids.push_back(contact->GetObjectID());
            positions.push_back(script.CreateRealArrayValue(xy));
        }
        return std::array{script.CreateRealValue(double(ids.size())),script.CreateRealArrayValue(ids),script.CreateValueArrayValue(positions)};
    }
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
	~StgShotManager()=default;
	void Work();
	void Render(int targetPriority);
	void RegistIntersectionTarget();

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
	struct Registration {int id;engine::world::Handle ticket;};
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
	ref_count_ptr<Texture> const& GetTexture(int index) { return listTexture_[index]; }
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

	ref_count_ptr<Texture> const& GetTexture();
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

struct ShotView {
    using Beam=engine::world::Beam;
    enum { OWNER_PLAYER=0, OWNER_ENEMY, OWNER_NULL, FRAME_FADEDELETE=30,
           LIFE_SPELL_UNREGIST=5, LIFE_SPELL_REGIST=256*256*256 };
    auto form() const {return valid()?data.form(row):Beam::normal;}
    auto slot() const {return data.laser_row[row];}
    engine::world::CurveHistory& history();
    void move_beam();
    bool outside();
    void beam_targets(std::vector<ref_count_ptr<StgIntersectionTarget>::unsync>& out);
    void convert_beam();
    void draw_loose(engine::math::Mat4& mat);
    void draw_straight(engine::math::Mat4& mat);
    void draw_curve(engine::math::Mat4& mat);
    static void _SetVertexPosition(VERTEX_TLX&,float,float,float z=1.f,float w=1.f);
    void _SetVertexUV(VERTEX_TLX&,float,float);
    static void _SetVertexColorARGB(VERTEX_TLX&,D3DCOLOR);

    using Columns=engine::world::ShotColumns<woo::Vec3,gstd::ref_count_ptr<Shader>>;
    StgStageScriptObjectManager* objects;
    StgStageController* stageController_;
    int idObject_;
    unsigned row;
    Columns& data;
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
    void SetX(double x){motion()->SetPositionX(x);if(form()==Beam::loose)data.lasers.tail_x[slot()]=x;}
    void SetY(double y){motion()->SetPositionY(y);if(form()==Beam::loose)data.lasers.tail_y[slot()]=y;}
    void RegisterTarget(StgIntersectionTarget* target);
    void RegistIntersectionTarget();
    void RenderOnShotManager(engine::math::Mat4& mat);
    void Intersect(ref_count_ptr<StgIntersectionTarget>::unsync ownTarget, ref_count_ptr<StgIntersectionTarget>::unsync otherTarget);
    auto GetIntersectionTargetList()->std::vector<ref_count_ptr<StgIntersectionTarget>::unsync>;
    void SetShotDataID(int id);
    void AddShot(int frame,int id,int radius,int angle);
    void SetFadeDelete(){
        if(data.fade[row]<0)data.fade[row]=ShotView::FRAME_FADEDELETE;
    }
    void ConvertToItem();
    void DeleteImmediate();
    void check_end(bool clock);
    void Work();
    void _SendDeleteEvent(int bit,std::optional<POINT> snapshot={});
    void _ConvertToItemAndSendEvent();
    StgShotData* _GetShotData();
    void _AddIntersectionRelativeTarget();
    void _AddReservedShotWork();
    int GetOwnerType() const{return data.side[row];}
    void SetOwnerType(int v){data.side[row]=v;}
    int GetDelay() const{return data.delay[row];}
    void SetDelay(int v){data.delay[row]=v;}
    int GetSourceBlendType() const{return data.source_blend[row];}
    void SetSourceBlendType(int v){data.source_blend[row]=v;}
    double GetLife() const{return data.life[row];}
    void SetLife(double v){data.life[row]=v;}
    double GetDamage() const{return data.damage[row];}
    void SetDamage(double v){data.damage[row]=v;}
    int GetShotDataID() const{return data.image[row];}
    bool IsEraseShot() const{return data.rules[row].erase;}
    void SetEraseShot(bool v){data.rules[row].erase=v;}
    bool IsSpellFactor() const{return data.rules[row].spell;}
    void SetSpellFactor(bool v){data.rules[row].spell=v;}
    bool IsAutoDelete() const{return data.rules[row].clip;}
    void SetAutoDelete(bool v){data.rules[row].clip=v;}
    void SetUserIntersectionMode(bool v){data.rules[row].custom=v;}
    void SetIntersectionEnable(bool v){data.rules[row].collision=v;}
    void SetItemChangeEnable(bool v){data.rules[row].convert=v;}
    void SetAutoDeleteFrame(int n){data.expiry[row]=n;}
};

#endif
