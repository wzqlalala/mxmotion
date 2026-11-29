#include "mPostSelectMenuFunction.h"
#include "mPostIdLineEdit.h"

//视口管理器/拾取公共函数（PreData，前后处理共用）
#include "mViewportModelManager.h"
#include "mViewportModel.h"
#include "PickCommonFunction.h"

//全局信号
#include "mMechGlobalSignals.h"

//渲染 SDK
#include "mxr/view/REBUILD_PostRend.h"
#include "mxr/data/SelectDataStruct.h"
#include "mxr/data/IPostRenderDataProxy.h"

#include <QHash>
#include <algorithm>
#include <set>
#include <utility>
#include <vector>

//与 mPostTreeSetOps.cpp 的引用环境保持一致（MeshSelectInfoData 在 mxr、PickDataType 在 MxFunctions）
using namespace MxFunctions;
using namespace mxr;

namespace PostWindow
{
	mPostSelectMenuFunction* mPostSelectMenuFunction::getInstance()
	{
		static mPostSelectMenuFunction instance;
		return &instance;
	}

	mPostSelectMenuFunction::mPostSelectMenuFunction(QObject* parent) : QObject(parent)
	{
		_nodeLineEdit = new mPostIdLineEdit();
		_eleLineEdit = new mPostIdLineEdit();
	}

	mPostSelectMenuFunction::~mPostSelectMenuFunction()
	{
	}

	/*
	* 单元→部件整表（真实单元号→部件号）：V2 代理无逐查口（getPartIdByEleId
	* 未实装，基类缺省恒 false），按 1D/2D/3D 三维全量表并集建 QHash，首部件
	* 命中（与 mPost3DResult q3ElePartMap 扫表口径一致）。某维接口失败按该维
	* 空表处理（fail-soft，旧数据代理对全族恒 false 时调用方得空表早退）。
	*/
	static void buildElePartMap(mxr::IPostModelRenderDataProxy* proxy, QHash<int, int>& map)
	{
		std::vector<int> rids;
		std::vector<int> partIds;
		for (int dim = 1; dim <= 3; ++dim)
		{
			rids.clear();
			partIds.clear();
			const bool ok = (dim == 1) ? proxy->getAll1DElements(rids, partIds)
				: (dim == 2) ? proxy->getAll2DElements(rids, partIds)
				: proxy->getAll3DElements(rids, partIds);
			if (!ok)
				continue;
			const std::size_t count = std::min(rids.size(), partIds.size());
			for (std::size_t i = 0; i < count; ++i)
				if (!map.contains(rids[i]))
					map.insert(rids[i], partIds[i]);
		}
	}

	// X2 恢复批：db 出参 helper 退役，换源 V2 渲染代理（节点/单元全量与归属
	// 均为当前帧渲染真值，帧语义贴合"选中视口里的东西"）。
	bool mPostSelectMenuFunction::getPostContext(mxr::REBUILD_PostRend*& postRend,
		mxr::IPostModelRenderDataProxy*& proxy)
	{
		postRend = nullptr;
		proxy = nullptr;
		if (!getCVM)
			return false;

		postRend = getCVM->getPostRenderWidget();
		if (postRend == nullptr)
			return false;

		const auto postRender = postRend->getPostRender();
		if (postRender == nullptr)
			return false;

		//空帧守卫：无结果帧数据时帧代理为空，UpdatePostWidgetHighlight 系列
		//会解引用空指针（mPostSectionForce 同判）
		mxr::PostFrameDataProxy* frameProxy = postRender->frameProxy(postRender->currentFrame());
		if (frameProxy == nullptr)
			return false;

		proxy = frameProxy->getModelRenderDataProxy();
		return proxy != nullptr;
	}

	void mPostSelectMenuFunction::slot_nodeIDSelect()
	{
		mxr::REBUILD_PostRend* postRend = nullptr;
		mxr::IPostModelRenderDataProxy* proxy = nullptr;
		if (!getPostContext(postRend, proxy))
			return;

		//拾取工具栏切换到"拾取节点"模式（模式索引见mCenterMainWindow拾取组：5=节点；
		//先校验视口上下文，再切模式，防空场景误切拾取模式）
		MechCommon::mMechGlobalSignals::getInstance()->activePickSig(5);

		const auto nodeIds = _nodeLineEdit->getIds();
		if (nodeIds.empty())
			return;

		//过滤掉结果数据中不存在的节点（全模型真实节点号表=当前帧渲染真值）
		std::vector<int> allNodes;
		if (!proxy->getAllNodeIds(allNodes))
			return;
		const std::set<int> allNodeSet(allNodes.cbegin(), allNodes.cend());

		std::vector<MeshSelectInfoData> nodes;
		nodes.reserve(nodeIds.size());
		for (int node : nodeIds)
		{
			if (allNodeSet.count(node) == 0)
				continue;
			MeshSelectInfoData n;
			n.dim = 0;
			n.data_id.node_id = node;
			n.part_id = 0;
			n.data_index.face_index = -1;
			n.depth = 0.0f;
			nodes.push_back(n);
		}
		if (nodes.empty())
			return;

		//clearPick 内部完成拾取数据清空+高亮刷新+ReadyToReadContainer广播+重绘
		getCVM->clearPick();
		postRend->getSelectionContainer()->getMeshSelectData()->UpdateSelectDataByType(
			mxr::SelectionOperate::ADD, mxr::SelectionInfoType::MeshNode, nodes);

		MechPreData::UpdatePostWidgetHighlight(postRend);
		postRend->updatePaint();
	}

	void mPostSelectMenuFunction::slot_eleIDSelect()
	{
		mxr::REBUILD_PostRend* postRend = nullptr;
		mxr::IPostModelRenderDataProxy* proxy = nullptr;
		if (!getPostContext(postRend, proxy))
			return;

		//拾取工具栏切换到"拾取单元"模式（模式索引见mCenterMainWindow拾取组：8=单元）
		MechCommon::mMechGlobalSignals::getInstance()->activePickSig(8);

		const auto eleIds = _eleLineEdit->getIds();
		if (eleIds.empty())
			return;

		//经全量表反查单元所属部件，不存在的单元过滤（只按真实号查哈希，不经
		//任何 rid/cid 下标换算，无 4da0474ab 修过的越界形态）
		QHash<int, int> elePartMap;
		buildElePartMap(proxy, elePartMap);
		if (elePartMap.isEmpty())
			return;

		std::vector<MeshSelectInfoData> eles;
		eles.reserve(eleIds.size());
		for (int ele : eleIds)
		{
			const int partId = elePartMap.value(ele, -1);
			if (partId < 0)
				continue;
			MeshSelectInfoData n;
			n.part_id = partId;
			n.dim = 2;
			n.data_id.element_id = ele;
			eles.push_back(n);
		}
		if (eles.empty())
			return;

		getCVM->clearPick();
		postRend->getSelectionContainer()->getMeshSelectData()->UpdateSelectDataByType(
			mxr::SelectionOperate::ADD, mxr::SelectionInfoType::MeshElement, eles);

		MechPreData::UpdatePostWidgetHighlight(postRend);
		postRend->updatePaint();
	}

	void mPostSelectMenuFunction::slot_reverseSelect()
	{
		if (!getCVM)
			return;

		mxr::REBUILD_PostRend* postRend = nullptr;
		mxr::IPostModelRenderDataProxy* proxy = nullptr;
		if (!getPostContext(postRend, proxy))
			return;

		int pickNum = 0;
		PickDataType pickType = getCVM->getPostPickDataType(pickNum);
		if (pickNum == 0)
			return;

		std::vector<MeshSelectInfoData> reversed;
		if (pickType == PickDataType::Element)
		{
			//当前拾取集（部件ID+单元ID二元组，与视口拾取写入的 part_id 同域可比）
			std::vector<MeshSelectInfoData> res = postRend->getSelectionContainer()->getMeshSelectData()
				->getSelectDataByType(mxr::SelectionInfoType::MeshElement);
			std::set<std::pair<int, int>> picked;
			for (const auto& r : res)
				picked.insert({ r.part_id, r.data_id.element_id });

			//补集=全量单元表减当前拾取。X1 收口 known-diff：旧版按部件可见
			//（getPartVisual）+单元可见（cell_info.is_show）过滤，显隐态现已写
			//渲染侧 IPostPartStateEditor（各帧代理自持）且无读回口，恢复版对
			//全量取补集——隐藏单元亦入选（高亮不可见但选择信息表可查）
			QHash<int, int> elePartMap;
			buildElePartMap(proxy, elePartMap);
			reversed.reserve(elePartMap.size());
			for (auto it = elePartMap.cbegin(); it != elePartMap.cend(); ++it)
			{
				if (picked.count({ it.value(), it.key() }) > 0)
					continue;
				MeshSelectInfoData d;
				d.part_id = it.value();
				d.dim = 2;
				d.data_id.element_id = it.key();
				reversed.push_back(d);
			}
		}
		else if (pickType == PickDataType::Node)
		{
			std::vector<MeshSelectInfoData> res = postRend->getSelectionContainer()->getMeshSelectData()
				->getSelectDataByType(mxr::SelectionInfoType::MeshNode);
			std::set<int> picked;
			for (const auto& r : res)
				picked.insert(r.data_id.node_id);

			std::vector<int> allNodes;
			if (!proxy->getAllNodeIds(allNodes))
				return;
			reversed.reserve(allNodes.size());
			for (int nodeId : allNodes)
			{
				if (picked.count(nodeId) > 0)
					continue;
				MeshSelectInfoData d;
				d.dim = 0;
				d.data_id.node_id = nodeId;
				d.part_id = 0;
				d.data_index.face_index = -1;
				d.depth = 0.0f;
				reversed.push_back(d);
			}
		}
		else
		{
			return;
		}

		getCVM->clearPick();
		if (!reversed.empty())
		{
			postRend->getSelectionContainer()->getMeshSelectData()->UpdateSelectDataByType(
				mxr::SelectionOperate::ADD,
				(pickType == PickDataType::Element) ? mxr::SelectionInfoType::MeshElement
					: mxr::SelectionInfoType::MeshNode,
				reversed);
		}

		MechPreData::UpdatePostWidgetHighlight(postRend);
		postRend->updatePaint();
	}

	void mPostSelectMenuFunction::slot_clearPick()
	{
		if (!getCVM)
		{
			return;
		}
		//clearPick 内部完成拾取数据清空+高亮刷新+ReadyToReadContainer广播+重绘
		getCVM->clearPick();
	}
}
