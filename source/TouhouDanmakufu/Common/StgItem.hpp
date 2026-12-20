#ifndef __TOUHOUDANMAKUFU_DNHSTG_ITEM__
#define __TOUHOUDANMAKUFU_DNHSTG_ITEM__

#include "StgCommon.hpp"
#include "StgIntersection.hpp"
#include "WooMath.hpp"

class StgItemDataList;
class StgStageScriptObjectManager;
class StgItemData;
class StgItemRenderer;
/**********************************************************
//StgItemManager
**********************************************************/
class StgItemManager {
public:
	enum {
		ITEM_1UP = -256 * 256,
		ITEM_1UP_S,
		ITEM_SPELL,
		ITEM_SPELL_S,
		ITEM_POWER,
		ITEM_POWER_S,
		ITEM_POINT,
		ITEM_POINT_S,

		ITEM_SCORE,
		ITEM_BONUS,

		ITEM_USER = 0,
	};

	StgItemManager(StgStageController* stageController);
	virtual ~StgItemManager();
	void Work();
	void Render(int targetPriority);

    int CreateItem(int type,_int64 owner=-1,bool active=true);
    void AddItem(int id);
    void Bonus(double x,double y);
    StgStageScriptObjectManager& Objects(){return *objects_;}
    void Tick(int id);
    bool Fade(int id);
    void Clip(int id);
    void SetImage(int id,int image);
	int GetItemCount() { return listObj_.size(); }

	SpriteList2D* GetItemRenderer() { return listSpriteItem_.GetPointer(); }
	SpriteList2D* GetDigitRenderer() { return listSpriteDigit_.GetPointer(); }
	std::vector<bool> GetValidRenderPriorityList();

	StgItemDataList* GetItemDataList() { return listItemData_.GetPointer(); }
	bool LoadItemData(std::wstring path, bool bReload = false);



	void CollectItemsAll();
	void CollectItemsByType(int type);
	void CollectItemsInCircle(DxCircle circle);
	void CancelCollectItems();

	bool IsDefaultBonusItemEnable() { return bDefaultBonusItemEnable_; }
	void SetDefaultBonusItemEnable(bool bEnable) { bDefaultBonusItemEnable_ = bEnable; }

private:
	StgStageController* stageController_;
	ref_count_ptr<SpriteList2D>::unsync listSpriteItem_;
	ref_count_ptr<SpriteList2D>::unsync listSpriteDigit_;
	ref_count_ptr<StgItemDataList>::unsync listItemData_;

    struct Registration {int id;engine::world::Handle ticket;};
    std::vector<Registration> listObj_;
    StgStageScriptObjectManager* objects_{};
    void Collect(int id);
    void Draw(int id, engine::math::Mat4 mat);
    void DrawUser(int id,engine::math::Mat4 mat);
    void _NotifyEventToPlayerScript(std::span<gstd::value const> args);
    void _NotifyEventToItemScript(std::span<gstd::value const> args);
	std::set<int> listItemTypeToPlayer_;
	std::list<DxCircle> listCircleToPlayer_;
	bool bAllItemToPlayer_;
	bool bCancelToPlayer_{};
	bool bDefaultBonusItemEnable_;
};

/**********************************************************
//StgItemDataList
**********************************************************/
class StgItemDataList {
public:
	enum {
		RENDER_TYPE_COUNT = 3,
		RENDER_ALPHA = 0,
		RENDER_ADD_RGB,
		RENDER_ADD_ARGB,
	};

public:
	StgItemDataList();
	virtual ~StgItemDataList();

	int GetTextureCount() { return listTexture_.size(); }
	ref_count_ptr<Texture> const& GetTexture(int index) { return listTexture_[index]; }
	ref_count_ptr<StgItemRenderer>::unsync GetRenderer(int index, int typeRender) { return listRenderer_[typeRender][index]; }
	std::vector<ref_count_ptr<StgItemRenderer>::unsync>* GetRendererList(int typeRender) { return &listRenderer_[typeRender]; }

	ref_count_ptr<StgItemData>::unsync GetData(int id) { return (id >= 0 && id < listData_.size()) ? listData_[id] : NULL; }

	bool AddItemDataList(std::wstring path, bool bReload);

private:
	void _ScanItem(std::vector<ref_count_ptr<StgItemData>::unsync>& listData, Scanner& scanner);
	void _ScanAnimation(ref_count_ptr<StgItemData>::unsync itemData, Scanner& scanner);
	std::vector<std::wstring> _GetArgumentList(Scanner& scanner);

	std::set<std::wstring> listReadPath_;
	std::vector<ref_count_ptr<Texture>> listTexture_;
	std::vector<std::vector<ref_count_ptr<StgItemRenderer>::unsync>> listRenderer_;
	std::vector<ref_count_ptr<StgItemData>::unsync> listData_;

};

class StgItemData {
	friend StgItemDataList;

private:
	struct AnimationData {
		RECT rcSrc_;
		int frame_;
	};

public:
	StgItemData(StgItemDataList* listItemData);
	virtual ~StgItemData();

	int GetTextureIndex() { return indexTexture_; }
	int GetItemType() { return typeItem_; }
	int GetRenderType() { return typeRender_; }
	RECT GetRect(int frame);
	RECT GetOut() { return rcOut_; }
	int GetAlpha() { return alpha_; }

	ref_count_ptr<Texture> const& GetTexture();
	StgItemRenderer* GetRenderer();
	StgItemRenderer* GetRenderer(int type);

private:
	StgItemDataList* listItemData_;
	int indexTexture_;

	int typeItem_;
	int typeRender_;
	RECT rcSrc_;
	RECT rcOut_;
	int alpha_;

	std::vector<AnimationData> listAnime_;
	int totalAnimeFrame_;
};

/**********************************************************
//StgItemRenderer
**********************************************************/
class StgItemRenderer : public RenderObjectTLX {
public:
	StgItemRenderer();
	virtual int GetVertexCount();
	virtual void Render();
	void AddVertex(VERTEX_TLX& vertex);
	void AddSquareVertex(VERTEX_TLX* listVertex);

private:
	int countRenderVertex_;
};
#endif
