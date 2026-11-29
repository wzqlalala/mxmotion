#include "mPostCorpusUiHelpers.h"   // qDbByName/qCurrentPostDb 过渡折回（X1 1c；1d 末随 db 消亡）
#include "mPostDisplayMenuFunction.h"
#include "mCommonFunctions.h"   // 色表值域经 ColorLegend 场景对象下发用的 PostCommon 助手（2026-11 统一 addObject 架构改道）
#include "mpostwindow_global.h"
#include <cmath>

//视口管理器/后处理GUI数据（PreData，前后处理共用）
#include "mViewportModelManager.h"
#include "mViewportModel.h"
#include "mPostGUIData.h"
#include "PickCommonFunction.h"

//全局信号
#include "mGlobalSignals.h"

//模型数据/结果数据库（RebuildBasicData）
#include "mPostDataManager.h"
#include "mPhysicalFieldEnum.h"
#include "mPostBridgeAttach.h"
#include "mIMxdbFileNewChain.h"   // postRegistryNameOf 过渡折名（X1 1c；1d 末随 db 消亡）   // X0：单元显隐写族分派（V2 编辑口/旧链回落 db）

//模型颜色渲染（2026-11-23）：分桶取色纯函数 + 材料桶归桶
#include "mPostModelColorMap.h"
#include "PostBridge/PostCorpusQuery.h"   // q 完整类型（parts(1) 部件全集；mIMxdbFileNewChain 只回 shared_ptr）

//全局信号总线（clickPostModelColorSig 接入/postModelColorChangedSig 回同步）
#include "mMechGlobalSignals.h"

//渲染 SDK
#include "mxr/view/REBUILD_PostRend.h"
#include "mxr/view/REBUILD_PostRender.h"
#include "mxr/view/mBaseRend.h"
#include "mxr/basic/CameraController.h"
#include "mxr/data/SelectDataStruct.h"
using namespace PostData;


//与 mPostTreeSetOps.cpp 的引用环境保持一致（PostData 命名空间类型在 PostData、
//操作枚举与选择数据结构在 mxr、PickDataType 在 MxFunctions）
using namespace MxFunctions;
using namespace mxr;

namespace PostWindow
{
	mPostDisplayMenuFunction* mPostDisplayMenuFunction::getInstance()
	{
		static mPostDisplayMenuFunction instance;
		return &instance;
	}

	mPostDisplayMenuFunction::mPostDisplayMenuFunction(QObject* parent) : QObject(parent)
	{
		//模型颜色渲染（2026-11-23 视图工具栏下拉）：MainWindow 按钮经总线转发到这里
		connect(MechCommon::mMechGlobalSignals::getInstance(),
			&MechCommon::mMechGlobalSignals::clickPostModelColorSig,
			this, &mPostDisplayMenuFunction::slot_setModelColorMode);
		//视口切换后回读当前后处理模型模式，同步工具栏勾选（前处理/曲线视口
		//无 guidata 上下文不发声——按钮已被 MainWindow 侧置灰）
		connect(MechPreData::mViewportModelManager::getInstance(),
			&MechPreData::mViewportModelManager::currentViewportChanged, this, [this](int) {
				mxr::REBUILD_PostRend* postRend = nullptr;
				mxr::REBUILD_PostRender* postRender = nullptr;
				MechPreData::mPostGUIData* guidata = nullptr;
				if (!getPostContext(postRend, postRender, guidata)) return;
				emit MechCommon::mMechGlobalSignals::getInstance()->
					postModelColorChangedSig(guidata->_modelColorMode);
			});
	}

	mPostDisplayMenuFunction::~mPostDisplayMenuFunction()
	{
	}

	// X1 件2：db 双出参（postDB/modelData）随库族退役不回归；三指针领取恢复，
	// 显隐写族（X0 分派）不再依赖 db，四槽复活（X2 手测项）。
	bool mPostDisplayMenuFunction::getPostContext(mxr::REBUILD_PostRend*& postRend,
		mxr::REBUILD_PostRender*& postRender, MechPreData::mPostGUIData*& guidata)
	{
		postRend = getCVM ? getCVM->getPostRenderWidget() : nullptr;
		if (postRend == nullptr) return false;

		//getPostRender返回shared_ptr（视口成员持有，生命周期随视口），此处取裸指针使用
		postRender = postRend->getPostRender().get();
		if (postRender == nullptr) return false;

		guidata = getCVM->getGUIDataByPostRender(postRend);
		if (guidata == nullptr) return false;

		return true;
	}


	void mPostDisplayMenuFunction::slot_changeViewList(bool next)
	{
		if (!getCVM)
		{
			return;
		}
		auto viewportPrivate = VMManager->getCurrentViewportPrivate();
		if (viewportPrivate == nullptr)
		{
			return;
		}
		mxr::mBaseRend* rend = viewportPrivate->getRendWidget();
		if (rend == nullptr)
		{
			return;
		}
		auto cameraController = rend->getCameraController();
		if (next)
		{
			cameraController->nextView();
		}
		else
		{
			cameraController->lastView();
		}
		VMManager->setCameraSyncTimer(500, 30, [rend]() {
			emit rend->signal_CameraSync();
			});
	}

	void mPostDisplayMenuFunction::slot_angleRotation(QString axis, double value)
	{
		if (!getCVM)
		{
			return;
		}
		auto viewportPrivate = VMManager->getCurrentViewportPrivate();
		if (viewportPrivate == nullptr)
		{
			return;
		}
		mxr::mBaseRend* rend = viewportPrivate->getRendWidget();
		if (rend == nullptr)
		{
			return;
		}
		if (axis.contains("Sz"))
		{
			if (axis.contains("-"))
			{
				rend->slotSetRotate_ByButton(value, ModeGeomTransf::Z_AXIS_MINUS);
			}
			else
			{
				rend->slotSetRotate_ByButton(value, ModeGeomTransf::Z_AXIS_PLUS);
			}
		}
		else if (axis.contains("Sy"))
		{
			if (axis.contains("-"))
			{
				rend->slotSetRotate_ByButton(value, ModeGeomTransf::Y_AXIS_MINUS);
			}
			else
			{
				rend->slotSetRotate_ByButton(value, ModeGeomTransf::Y_AXIS_PLUS);
			}
		}
		else if (axis.contains("Sx"))
		{
			if (axis.contains("-"))
			{
				rend->slotSetRotate_ByButton(value, ModeGeomTransf::X_AXIS_MINUS);
			}
			else
			{
				rend->slotSetRotate_ByButton(value, ModeGeomTransf::X_AXIS_PLUS);
			}
		}
		rend->updatePaint();
	}

	void mPostDisplayMenuFunction::slot_directionPan(QString direction, double value)
	{
		if (!getCVM)
		{
			return;
		}
		auto viewportPrivate = VMManager->getCurrentViewportPrivate();
		if (viewportPrivate == nullptr)
		{
			return;
		}
		mxr::mBaseRend* rend = viewportPrivate->getRendWidget();
		if (rend == nullptr)
		{
			return;
		}
		if (direction.contains("up"))
		{
			rend->slotSetTranslate_ByButton(0, rend->height() * value / 200.0, ModeGeomTransf::UP_DOWN_MOVE);
		}
		else if (direction.contains("down"))
		{
			rend->slotSetTranslate_ByButton(0, -rend->height() * value / 200.0, ModeGeomTransf::UP_DOWN_MOVE);
		}
		else if (direction.contains("left"))
		{
			rend->slotSetTranslate_ByButton(-rend->width() * value / 200.0, 0, ModeGeomTransf::LEFT_RIGHT_MOVE);
		}
		else if (direction.contains("right"))
		{
			rend->slotSetTranslate_ByButton(rend->width() * value / 200.0, 0, ModeGeomTransf::LEFT_RIGHT_MOVE);
		}
		rend->updatePaint();
	}

	void mPostDisplayMenuFunction::slot_valueZoom(bool zoomin, double value)
	{
		if (!getCVM)
		{
			return;
		}
		auto viewportPrivate = VMManager->getCurrentViewportPrivate();
		if (viewportPrivate == nullptr)
		{
			return;
		}
		mxr::mBaseRend* rend = viewportPrivate->getRendWidget();
		if (rend == nullptr)
		{
			return;
		}
		auto cameraController = rend->getCameraController();
		auto boundingSphere = cameraController->getBoundingSphere();
		double currentPercent = ((boundingSphere.valid() && boundingSphere.radius() > 0) ? boundingSphere.radius() : 100.0) * 100 / cameraController->getCameraState().ortho_zoom;
		if (zoomin)
		{
			rend->SetZoomAtViewCenter_ByPercent(currentPercent * value);
		}
		else
		{
			rend->SetZoomAtViewCenter_ByPercent(currentPercent / value);
		}
		VMManager->setCameraSyncTimer(500, 30, [rend]() {
			emit rend->signal_CameraSync();
			});
		rend->updatePaint();
	}

	void mPostDisplayMenuFunction::slot_setAllBeamVolume(bool show)
	{
		mxr::REBUILD_PostRend* postRend = nullptr;
		mxr::REBUILD_PostRender* postRender = nullptr;
		MechPreData::mPostGUIData* guidata = nullptr;
		if (!getPostContext(postRend, postRender, guidata))
			return;

		return;   // // X1 件2：部件集源随库族退役断供，本槽段坍缩（X2 手测）。
	}

	void mPostDisplayMenuFunction::slot_setAllRodVolume(bool show)
	{
		mxr::REBUILD_PostRend* postRend = nullptr;
		mxr::REBUILD_PostRender* postRender = nullptr;
		MechPreData::mPostGUIData* guidata = nullptr;
		if (!getPostContext(postRend, postRender, guidata))
			return;

		// X1 件2：部件集源随库族退役断供，本槽段坍缩（X2 手测）。

		auto currentViewportPrivate = dynamic_cast<MechPreData::mPostViewportPrivate*>(VMManager->getCurrentViewportPrivate());
		// X1 件2：杆件集源（db）随库族退役，本槽段坍缩（X2 手测）。
		return;
	}


	void mPostDisplayMenuFunction::slot_maskModel()
	{
		mxr::REBUILD_PostRend* postRend = nullptr;
		mxr::REBUILD_PostRender* postRender = nullptr;
		MechPreData::mPostGUIData* guidata = nullptr;
		if (!getPostContext(postRend, postRender, guidata))
			return;

		int pickNum = 0;
		PickDataType pickType = getCVM->getPostPickDataType(pickNum);
		if (pickNum == 0) return;

		if (pickType == PickDataType::Element)
		{
			std::vector<MeshSelectInfoData> res = postRend->getSelectionContainer()->getMeshSelectData()->getSelectDataByType(mxr::SelectionInfoType::MeshElement);
			QHash<int, QList<int>> partEles{};
			for (auto r : res)
			{
				if (partEles.constFind(r.part_id) != partEles.cend())
				{
					partEles[r.part_id].append(r.data_id.element_id);
				}
				else
				{
					QList<int> eleids{};
					eleids.append(r.data_id.element_id);
					partEles.insert(r.part_id, eleids);
				}
			}

			//受影响部件=拾取所在部件：面拓扑按新显隐重分类（修：隐藏后邻接面
			//残留"内部面"分类→穿透空洞）
			std::set<int> affected;
			// X1 1c 名键修复：写族分派按 postName 匹配视口（与 getPostDataName 直比），
			// 空串对已登记结果名的视口恒不命中=写入静默落空，须传视口登记名
			const QString postName = postRend->getPostDataName();
			auto it = partEles.begin();
			while (it != partEles.end())
			{
				MIOFile::setPostEleVisualDispatch(postName, postRend->getViewportName(), it.key(), it.value(), false);   // X0：显隐写族分派
				++it;
			}


			auto* rebuildProxy = postRender->frameProxy(postRender->currentFrame());   // S5 门面直接替换：getCurFrameDataProxy→frameProxy(currentFrame())（F8：换帧/重装载后重取）
			if (rebuildProxy != nullptr)
				rebuildProxy->getModelRenderDataProxy()->RebuildModelData();
			postRender->updateAllModelOperate(mxr::ImportOperate);
			postRender->updateAllModelOperate(mxr::UpdateMinMax);
			postRend->updatePaint();
			updateMaxAndMinData();

		}
		getCVM->clearPick();
	}

	void mPostDisplayMenuFunction::slot_maskOtherModel()
	{
		mxr::REBUILD_PostRend* postRend = nullptr;
		mxr::REBUILD_PostRender* postRender = nullptr;
		MechPreData::mPostGUIData* guidata = nullptr;
		if (!getPostContext(postRend, postRender, guidata))
			return;

		//先校验拾取：无拾取时不做"先全部隐藏"的中间状态变更
		int pickNum = 0;
		PickDataType pickType = getCVM->getPostPickDataType(pickNum);
		if (pickNum == 0 || pickType != PickDataType::Element) return;

		//隐藏其他 = 全显→反转（全隐）→再显示拾取的单元
		// X1 1c 名键修复：写族分派按 postName 匹配视口，空串恒不命中已登记结果名的视口
		const QString postName = postRend->getPostDataName();
		MIOFile::setPostAllEleShowDispatch(postName, postRend->getViewportName());   // X0：显隐写族分派
		MIOFile::setPostEleReserveShowDispatch(postName, postRend->getViewportName());   // 2026-11-23 反转显示修复：全隐中间步原走帧级口只反转当前帧（其余帧仍全显），改库级口与会话账本三路同口径（切帧/新装帧保持）

		std::vector<MeshSelectInfoData> res = postRend->getSelectionContainer()->getMeshSelectData()->getSelectDataByType(mxr::SelectionInfoType::MeshElement);
		QHash<int, QList<int>> partEles{};
		for (auto r : res)
		{
			if (partEles.constFind(r.part_id) != partEles.cend())
			{
				partEles[r.part_id].append(r.data_id.element_id);
			}
			else
			{
				QList<int> eleids{};
				eleids.append(r.data_id.element_id);
				partEles.insert(r.part_id, eleids);
			}
		}

		auto it = partEles.begin();
		while (it != partEles.end())
		{
			MIOFile::setPostEleVisualDispatch(postName, postRend->getViewportName(), it.key(), it.value(), true);   // X0：显隐写族分派
			++it;
		}


		auto* rebuildProxy = postRender->frameProxy(postRender->currentFrame());   // S5 门面直接替换：getCurFrameDataProxy→frameProxy(currentFrame())（F8：换帧/重装载后重取）
		if (rebuildProxy != nullptr)
			rebuildProxy->getModelRenderDataProxy()->RebuildModelData();
		postRender->updateAllModelOperate(mxr::ImportOperate);
		postRender->updateAllModelOperate(mxr::UpdateMinMax);
		postRend->updatePaint();
		updateMaxAndMinData();

		getCVM->clearPick();
	}

	void mPostDisplayMenuFunction::slot_reverseMaskModel()
	{
		mxr::REBUILD_PostRend* postRend = nullptr;
		mxr::REBUILD_PostRender* postRender = nullptr;
		MechPreData::mPostGUIData* guidata = nullptr;
		if (!getPostContext(postRend, postRender, guidata))
			return;

		// X1 1c 名键修复：写族分派按 postName 匹配视口，空串恒不命中已登记结果名的视口
		const QString postName = postRend->getPostDataName();
		MIOFile::setPostEleReserveShowDispatch(postName, postRend->getViewportName());   // 2026-11-23 反转显示修复：原帧级口只写当前帧（播放动画换帧后各帧全显=视觉失效），改库级口与会话账本三路同口径


		auto* rebuildProxy = postRender->frameProxy(postRender->currentFrame());   // S5 门面直接替换：getCurFrameDataProxy→frameProxy(currentFrame())（F8：换帧/重装载后重取）
		if (rebuildProxy != nullptr)
			rebuildProxy->getModelRenderDataProxy()->RebuildModelData();
		postRender->updateAllModelOperate(mxr::ImportOperate);
		postRender->updateAllModelOperate(mxr::UpdateMinMax);
		postRender->updateHighLightRender();

		updateMaxAndMinData();

		getCVM->clearPick();
	}

	void mPostDisplayMenuFunction::slot_showAllModel()
	{
		mxr::REBUILD_PostRend* postRend = nullptr;
		mxr::REBUILD_PostRender* postRender = nullptr;
		MechPreData::mPostGUIData* guidata = nullptr;
		if (!getPostContext(postRend, postRender, guidata))
			return;

		// X1 1c 名键修复：写族分派按 postName 匹配视口，空串恒不命中已登记结果名的视口
		const QString postName = postRend->getPostDataName();
		MIOFile::setPostAllEleShowDispatch(postName, postRend->getViewportName());   // X0：显隐写族分派


		auto* rebuildProxy = postRender->frameProxy(postRender->currentFrame());   // S5 门面直接替换：getCurFrameDataProxy→frameProxy(currentFrame())（F8：换帧/重装载后重取）
		if (rebuildProxy != nullptr)
			rebuildProxy->getModelRenderDataProxy()->RebuildModelData();
		postRender->updateAllModelOperate(mxr::ImportOperate);
		postRender->updateAllModelOperate(mxr::UpdateMinMax);
		postRend->updatePaint();
		updateMaxAndMinData();

		getCVM->clearPick();
	}

	void mPostDisplayMenuFunction::updateMaxAndMinData()
	{
		mxr::REBUILD_PostRend* postRend = getCVM ? getCVM->getPostRenderWidget() : nullptr;
		if (postRend == nullptr) return;
		auto postRender = postRend->getPostRender();
		if (postRender == nullptr) return;
		// S5 门面直接替换：getCurFrameDataProxy 消亡→frameProxy(currentFrame()) 现取（F8：换帧/重装载后重取）
		mxr::PostFrameDataProxy* curFrameProxy = postRender->frameProxy(postRender->currentFrame());
		if (curFrameProxy == nullptr) return;
		mxr::IPostRendQueryDataProxy* query_proxy = dynamic_cast<mxr::IPostRendQueryDataProxy*>(curFrameProxy->getRendQueryDataProxy());

		MechPreData::mPostGUIData* guidata = getCVM->getGUIDataByPostRender(postRend);
		if (guidata != nullptr)
		{
			float maxval;
			float minval;
			if (guidata->_rangeIndex == 0)
			{
				maxval = query_proxy->getOriginalMaxData();
				minval = query_proxy->getOriginalMinData();
			}
			else if (guidata->_rangeIndex == 1)
			{
				mxr::IPostModelRenderDataProxy* model_proxy = dynamic_cast<mxr::IPostModelRenderDataProxy*>(curFrameProxy->getModelRenderDataProxy());
				if (model_proxy == nullptr)
				{
					return;
				}
				auto cur_min_max = model_proxy->getPartMinMax();
				minval = cur_min_max.first;
				maxval = cur_min_max.second;
			}
			else
			{
				return;
			}
			//值域非法（倒挂/非有限）＝数据未就绪：静默跳过，不弹"最大值不能小于最小值"打扰
			if (!(maxval >= minval) || !std::isfinite(maxval) || !std::isfinite(minval))
			{
				return;
			}
			{   // 首笔：只刷新图例窗 Max/Min 数字（只改窗显示，不动云图着色范围）
			    // 本函数内另有配套的实例值域写入（旧 setMinMaxData 等价段），两笔成对
			    mxr::ColorLegendParams _lg;
			    _lg.updateMask = mxr::ColorLegendParams::Mask_ValueRangeWindowOnly;
			    _lg.targetFrame = -1;
			    _lg.valueMin = minval;
			    _lg.valueMax = maxval;
			    PostCommon::ensureUpdateSceneObject(postRender.get(), _lg);
			}
			query_proxy->setCurrentMaxData(maxval);
			query_proxy->setCurrentMinData(minval);
			{
			    // 设置云图着色值域（内部会联动刷新图例窗数字与刷新链）——旧 setMinMaxData 的等价写入
			    mxr::ColorLegendParams _lg;
			    _lg.updateMask = mxr::ColorLegendParams::Mask_ValueRange;
			    _lg.valueMin = minval;
			    _lg.valueMax = maxval;
			    PostCommon::ensureUpdateSceneObject(postRender.get(), _lg);
			}
			postRend->updatePaint();
			guidata->_cloudMaxValue = maxval;
			guidata->_cloudMinValue = minval;
		}
	}

	// ===== 模型颜色渲染（2026-11-23 视图工具栏下拉：按部件/按材料/按属性） =====

	void mPostDisplayMenuFunction::slot_setModelColorMode(int mode)
	{
		if (mode < 0 || mode > 2) return;
		mxr::REBUILD_PostRend* postRend = nullptr;
		mxr::REBUILD_PostRender* postRender = nullptr;
		MechPreData::mPostGUIData* guidata = nullptr;
		if (!getPostContext(postRend, postRender, guidata)) return;

		guidata->_modelColorMode = mode;
		//云图着色中仅记录（点"清除渲染"后按新模式显示）；未着色立即应用
		if (!guidata->_cloudRenderApplied)
			applyModelColorMode(postRend, postRender, guidata);
		//回同步工具栏勾选态
		emit MechCommon::mMechGlobalSignals::getInstance()->postModelColorChangedSig(mode);
	}

	void mPostDisplayMenuFunction::applyModelColorMode()
	{
		mxr::REBUILD_PostRend* postRend = nullptr;
		mxr::REBUILD_PostRender* postRender = nullptr;
		MechPreData::mPostGUIData* guidata = nullptr;
		if (!getPostContext(postRend, postRender, guidata)) return;
		applyModelColorMode(postRend, postRender, guidata);
	}

	void mPostDisplayMenuFunction::applyModelColorMode(mxr::REBUILD_PostRend* postRend,
		mxr::REBUILD_PostRender* postRender, MechPreData::mPostGUIData* guidata)
	{
		if (postRend == nullptr || postRender == nullptr || guidata == nullptr) return;
		const int mode = guidata->_modelColorMode;

		//部件全集（置灰判定）：q.parts(1)=帧1初始模型部件号表（材料桶同帧口径）
		QVector<int> allPartIds;
		const QString postName = postRend->getPostDataName();
		if (const auto q = MIOFile::findPostCorpusQuery(postName))
			for (int pid : q->parts(1))
				allPartIds.push_back(pid);

		//分桶取色：按部件=空覆盖表（渲染层回落缺省色板）；按材料/按属性=桶序
		//8 色板循环，无归属部件（含"default"占位）置灰
		const PostMaterialSectionBuckets buckets = (mode == 0)
			? PostMaterialSectionBuckets{}   // 按部件不取桶，省一次桥会话还原
			: postMaterialSectionBuckets(postName);
		const QHash<int, PostPartColor> colorMap = postModelColorMap(mode, allPartIds, buckets);

		//覆盖表经渲染会话级下发（空=清覆盖）：权威落账+全部在册代理扇出+新装帧
		//构造期重放（动画异步装帧不丢色；矢量场覆盖 setVectorFieldOverride 同款
		//三路生命周期）
		std::vector<std::pair<int, glm::vec3>> overrideColors;
		overrideColors.reserve(static_cast<std::size_t>(colorMap.size()));
		for (auto it = colorMap.cbegin(); it != colorMap.cend(); ++it)
			overrideColors.emplace_back(it.key(),
				glm::vec3(it.value().r, it.value().g, it.value().b));
		postRender->setPartColorOverride(overrideColors);

		//重传部件色纹理（ColorAllPartOperate→updateOtherSSBO→getSolidColorBuffer）
		//+ 回纯色模式；云图着色状态由调用方收尾（slot_clearRendering 置 false）
		postRender->updateAllModelOperate(ColorAllPartOperate);
		postRender->updateAllModelOperate(ShowSolidColor);
		postRend->updatePaint();
	}
}
