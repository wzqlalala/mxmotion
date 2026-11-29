//---------------------------------------
// 临时功能：后处理线段-网格求交薄适配器
// 算法本体在渲染库 mxr::postalg::SegmentMeshIntersection（金样本单测锁定行为，
// 边界判定看似怪异但为有意行为，勿在任一侧"顺手修正"）。
// 本文件只做三件事：取数组装中性快照、端点真实 ID 换算连续 ID、QVector3D
// 与 glm::vec3 的出入参边界转换。
//---------------------------------------
// X1 件4（裁定③ A 案）：快照取数自旧 db（mPostModelData/mPostDataBase）换源为
// 渲染 V2 代理供给（IPostModelRenderDataProxy/IPostRendQueryDataProxy）+ q 位移
// 增强口。换源后的口径差异（known-diff 三笔，均登记 X2 手测清单复核）：
//   1. faces_by_cid 与 faces_by_rid 同源真实单元号查表——旧链 faces_by_cid 先
//      经 cell_rid_to_cid 换连续号再查；rid≠cid 的语料上两表将同值（旧链真实
//      不同）。V2 行表 rid 即查即用，连续号查表无独立等价物，裁定按同源处理。
//   2. 面表源=V2 可见边界面表（getMeshSurfaceByElementId，随显隐编辑联动——
//      隐藏单元反查得空表，邻面暴露挂可见属主）；旧链为 ParseMesh 重建的静态
//      外面表。内部单元两链都得空面表；显隐联动是裁定③的本意增强。
//   3. q 为空（或无效）时形变位移恒零——旧链此处回落 db 位移哈希；native/vtk
//      断供（1b）后无桥会话语料已不存在，纯防御口径。
// 另两处旧链怪癖的复刻说明见取数段行内注释（缺映射节点跳过 / 未命中面号空表）。
#include "ZsTempRender.h"
#include "mxr/postalg/SegmentMeshIntersection.h"
#include "PostBridge/PostCorpusQuery.h"

IOFILE_NAMESPACE_BEGIN

ZsTempRender::~ZsTempRender()
{
}

namespace {

// QVector3D 与 glm::vec3 的边界转换（本文件唯一转换点：逐分量直拷，不做任何数值运算）
glm::vec3 toGlm(const QVector3D& v)
{
	return glm::vec3(v.x(), v.y(), v.z());
}

QVector3D toQt(const glm::vec3& v)
{
	return QVector3D(v.x, v.y, v.z);
}

// 取数段：组装中性快照。快照契约详见 mxr/postalg/SegmentMeshIntersection.h 头注释：
//   - 节点坐标在此烘焙形变（原始坐标 + 形变比例 × 位移；位移缺失视为零位移），
//     算法侧不再消费位移场与形变比例
//   - 面表下标 = 面号（getMeshSurfaceByElementId 的 surfaceId 系，升序），与
//     faces_by_rid / faces_by_cid 里的面 ID 同域
//   - dim2/dim3 单元各按单元表序存放
//
// 三口防御：渲染查询代理或模型代理任一为空返回空快照（调用方按零命中处理，
// 与旧链入口空指针早退同观感）。
mxr::postalg::SegmentMeshSnapshot buildSegmentMeshSnapshot(
	int frame_id,
	mxr::IPostRendQueryDataProxy* postRendQueryDataProxy,
	mxr::IPostModelRenderDataProxy* postModelRenderDataProxy,
	postbridge::PostCorpusQuery* corpusQuery
)
{
	mxr::postalg::SegmentMeshSnapshot snapshot;
	if (!postRendQueryDataProxy || !postModelRenderDataProxy)
		return snapshot;
	const bool useQuery = (corpusQuery != nullptr && corpusQuery->valid());
	const auto& dis_scale = postRendQueryDataProxy->getDeformationScale();	// 形变缩放（按轴分量）

	// —— 节点表：真实号全表 → 连续号定位 + 坐标批取 + 位移烘焙 ——
	// getAllNodeIds 出全表真实号；getVertexByNodeRealIds 与入参同序出坐标
	//（glm 双精度源在代理内已收窄）。连续号=-1 的未映射节点跳过（旧链 db
	// 全节点在册无此态；正常语料 nodeSourceIds 全映射，防御口径）。
	std::vector<int> node_real;
	std::vector<glm::vec3> node_pos_raw;
	if (postModelRenderDataProxy->getAllNodeIds(node_real)
		&& postModelRenderDataProxy->getVertexByNodeRealIds(node_real, node_pos_raw)
		&& node_real.size() == node_pos_raw.size())
	{
		std::vector<int> cids(node_real.size(), -1);
		int node_count = 0;
		for (std::size_t i = 0; i < node_real.size(); ++i)
		{
			cids[i] = postModelRenderDataProxy->getContinueNodeIdByRealNodeId(node_real[i]);
			if (cids[i] + 1 > node_count)
				node_count = cids[i] + 1;
		}
		snapshot.node_positions.resize(node_count);
		snapshot.node_real_ids.resize(node_count);
		for (std::size_t i = 0; i < node_real.size(); ++i)
		{
			if (cids[i] < 0)
				continue;
			QVector3D d;
			if (useQuery)
			{
				// q 位移是双精度 Vec3；收窄回 float 后与旧链哈希值同位（旧链装载期
				// 做过同样的 double→float 收窄），下游 float 算式逐位不变
				const MxPostStruct::Vec3 dq = corpusQuery->node(node_real[i]).displacement(frame_id);
				d = QVector3D(static_cast<float>(dq.x), static_cast<float>(dq.y), static_cast<float>(dq.z));
			}
			// q 空时 d 保持零向量（known-diff 3：旧链回落 db 位移哈希，断供后纯防御）
			const glm::vec3& p = node_pos_raw[i];
			snapshot.node_positions[cids[i]] = toGlm(QVector3D(
				p.x + dis_scale.x() * d.x(),
				p.y + dis_scale.y() * d.y(),
				p.z + dis_scale.z() * d.z()));
			snapshot.node_real_ids[cids[i]] = node_real[i];
		}
	}

	// —— 部件/单元表：行表（真实单元号+部件号）分桶 ——
	// getAll2D/3DElements 是全局行表，按部件号聚出部件清单（升序去重，与旧链
	// getAllPartsIDs 的部件遍历序等价承载）；每个单元的面表按 surfaceId 系落
	// 进 part.faces（下标=面号），面节点经 getNodeIdsBySurfaceId（出真实号）换
	// 连续号（快照契约：face.node_ids 为连续节点 ID）。
	std::vector<int> dim2_rids, dim2_parts, dim3_rids, dim3_parts;
	postModelRenderDataProxy->getAll2DElements(dim2_rids, dim2_parts);
	postModelRenderDataProxy->getAll3DElements(dim3_rids, dim3_parts);

	std::map<int, std::vector<const std::vector<int>*>> part_rows; // 部件号 → 该部件的（rid 表, 维度）行源
	std::map<int, std::vector<int>> part_dim2, part_dim3;
	for (std::size_t i = 0; i < dim2_rids.size(); ++i)
		part_dim2[dim2_parts[i]].push_back(dim2_rids[i]);
	for (std::size_t i = 0; i < dim3_rids.size(); ++i)
		part_dim3[dim3_parts[i]].push_back(dim3_rids[i]);

	for (const auto& kv : part_dim2)
	{
		mxr::postalg::SegmentMeshPart part;
		part.part_id = kv.first;
		part.visual = postRendQueryDataProxy->getPartVisible(kv.first);
		mxr::AABB loc_aabb;
		postModelRenderDataProxy->getBoundingBox(kv.first, loc_aabb);
		part.aabb_min = toGlm(loc_aabb.minEdge);
		part.aabb_max = toGlm(loc_aabb.maxEdge);
		snapshot.parts.push_back(std::move(part));
	}
	for (const auto& kv : part_dim3)
	{
		if (part_dim2.count(kv.first) > 0)
			continue; // 同部件已在 2D 桶建过
		mxr::postalg::SegmentMeshPart part;
		part.part_id = kv.first;
		part.visual = postRendQueryDataProxy->getPartVisible(kv.first);
		mxr::AABB loc_aabb;
		postModelRenderDataProxy->getBoundingBox(kv.first, loc_aabb);
		part.aabb_min = toGlm(loc_aabb.minEdge);
		part.aabb_max = toGlm(loc_aabb.maxEdge);
		snapshot.parts.push_back(std::move(part));
	}

	for (auto& part : snapshot.parts)
	{
		const auto fill_dim = [&](const std::vector<int>& rids, int dim,
		                          std::vector<mxr::postalg::SegmentMeshElement>& elements)
		{
			elements.resize(rids.size());
			for (std::size_t i = 0; i < rids.size(); ++i)
			{
				const int mesh_rid = rids[i];
				mxr::postalg::SegmentMeshElement& ele = elements[i];
				ele.element_id = mesh_rid;
				// 单元可见性：本批新虚口（V2 实装=部件隐藏集与单元隐藏集任一命中即
				// 不可见；旧代理缺省恒 true=旧代理面无单元级状态时的原语义）
				ele.visual = postRendQueryDataProxy->isElementVisible(part.part_id, mesh_rid);
				// 面表：升序 surfaceId（getMeshSurfaceByElementId 契约）；faces_by_cid
				// 同源（known-diff 1：旧链先换连续号再查，rid≠cid 语料两表同值）
				std::vector<int> face_ids;
				postModelRenderDataProxy->getMeshSurfaceByElementId(part.part_id, mesh_rid, face_ids);
				ele.faces_by_rid = face_ids;
				ele.faces_by_cid = face_ids;
				for (int surface_id : face_ids)
				{
					if (surface_id < 0)
						continue;
					if (static_cast<std::size_t>(surface_id) >= part.faces.size())
						part.faces.resize(static_cast<std::size_t>(surface_id) + 1);
					auto& face_node_ids = part.faces[static_cast<std::size_t>(surface_id)].node_ids;
					if (!face_node_ids.empty())
						continue; // 同面多属主共享：首见已填（暴露面属主口径同面汤）
					std::vector<int> face_nodes_real;
					postModelRenderDataProxy->getNodeIdsBySurfaceId(part.part_id, surface_id, face_nodes_real);
					face_node_ids.reserve(face_nodes_real.size());
					for (int real : face_nodes_real)
					{
						const int cid = postModelRenderDataProxy->getContinueNodeIdByRealNodeId(real);
						face_node_ids.push_back(cid); // 未映射得 -1：旧链无此态，透传由算法侧查无命中
					}
				}
				// 单元全部节点（连续节点 ID；getIntersectedNodeIDs 的输出内容）
				std::vector<int> elem_nodes_real;
				postModelRenderDataProxy->getNodeIdsByEleIdWithoutBuild(part.part_id, mesh_rid, elem_nodes_real);
				ele.node_ids.reserve(elem_nodes_real.size());
				for (int real : elem_nodes_real)
					ele.node_ids.push_back(postModelRenderDataProxy->getContinueNodeIdByRealNodeId(real));
			}
		};
		const auto it2 = part_dim2.find(part.part_id);
		if (it2 != part_dim2.end())
			fill_dim(it2->second, 2, part.dim2_elements);
		const auto it3 = part_dim3.find(part.part_id);
		if (it3 != part_dim3.end())
			fill_dim(it3->second, 3, part.dim3_elements);
	}
	return snapshot;
}

// 每次调用装配算法实例并同步容差：setEpsilon 之后继续调本类其他入口，容差仍生效
mxr::postalg::SegmentMeshIntersection makeAlgorithm(float epsilon)
{
	mxr::postalg::SegmentMeshIntersection alg;
	alg.setEpsilon(epsilon);
	return alg;
}

// 端点真实号→连续号：V2 代理换算口。缺映射口径差记账：代理查不到给 -1，旧
// nodeidmap 哈希缺省给 0；这里把 -1 压回 0（稳定组 O3-1 先例）——旧行为是
// 缺键的端点锚到 0 号节点参与求交，逐位保留该行为。连续号在算法侧是快照
// 数组下标，-1 直接透传会越界，压 0 是唯一安全口径。
int resolveContinuousId(int realId, mxr::IPostModelRenderDataProxy* postModelRenderDataProxy)
{
	const int cid = postModelRenderDataProxy->getContinueNodeIdByRealNodeId(realId);
	return (cid >= 0) ? cid : 0;
}

} // namespace

// ---- 公有入口：组装快照 → 端点真实 ID 换算连续 ID → 转调算法 → 出参 glm→QVector3D ----

void ZsTempRender::chooseNode(
	int realID0, int realID1, int divide, int frame_id,
	mxr::IPostRendQueryDataProxy* postRendQueryDataProxy,
	mxr::IPostModelRenderDataProxy* postModelRenderDataProxy,
	std::vector<std::pair<int, int>>& out_ele_ids,	// <partID,meshID>
	std::vector<QVector3D>& out_point_poses,
	std::vector<std::set<int>>& out_point_in_ele,
	postbridge::PostCorpusQuery* corpusQuery
)
{
	const mxr::postalg::SegmentMeshSnapshot snapshot = buildSegmentMeshSnapshot(
		frame_id, postRendQueryDataProxy, postModelRenderDataProxy, corpusQuery);
	const int cid0 = resolveContinuousId(realID0, postModelRenderDataProxy);
	const int cid1 = resolveContinuousId(realID1, postModelRenderDataProxy);

	std::vector<glm::vec3> point_poses;
	auto alg = makeAlgorithm(EPSILON);
	alg.chooseNode(cid0, cid1, divide, snapshot, out_ele_ids, point_poses, out_point_in_ele);
	out_point_poses.reserve(point_poses.size());
	for (const auto& p : point_poses)
		out_point_poses.push_back(toQt(p));
}

void ZsTempRender::chooseNode(int realID0, int realID1, int frame_id, mxr::IPostRendQueryDataProxy* postRendQueryDataProxy, mxr::IPostModelRenderDataProxy* postModelRenderDataProxy, std::vector<std::pair<int, int>>& out_ele_ids, std::vector<QVector3D>& out_point_poses, postbridge::PostCorpusQuery* corpusQuery)
{
	const mxr::postalg::SegmentMeshSnapshot snapshot = buildSegmentMeshSnapshot(
		frame_id, postRendQueryDataProxy, postModelRenderDataProxy, corpusQuery);
	const int cid0 = resolveContinuousId(realID0, postModelRenderDataProxy);
	const int cid1 = resolveContinuousId(realID1, postModelRenderDataProxy);

	std::vector<glm::vec3> point_poses;
	auto alg = makeAlgorithm(EPSILON);
	alg.chooseNode(cid0, cid1, snapshot, out_ele_ids, point_poses);
	out_point_poses.reserve(point_poses.size());
	for (const auto& p : point_poses)
		out_point_poses.push_back(toQt(p));
}

void ZsTempRender::chooseNode(int realID0, int realID1, int frame_id, mxr::IPostRendQueryDataProxy* postRendQueryDataProxy, mxr::IPostModelRenderDataProxy* postModelRenderDataProxy,
    std::vector<std::pair<int, int>>& out_ele_ids, std::vector<QVector3D>& out_point_poses, std::map<QVector3D, std::pair<int, int>, CompareVectors>& out_point_to_element,
    postbridge::PostCorpusQuery* corpusQuery)
{
    std::map<QVector3D, HitPointInfo, CompareVectors> unused;
    chooseNode(realID0, realID1, frame_id, postRendQueryDataProxy, postModelRenderDataProxy,
        out_ele_ids, out_point_poses, out_point_to_element, unused, corpusQuery);
}

void ZsTempRender::chooseNode(int realID0, int realID1, int frame_id, mxr::IPostRendQueryDataProxy* postRendQueryDataProxy, mxr::IPostModelRenderDataProxy* postModelRenderDataProxy,
    std::vector<std::pair<int, int>>& out_ele_ids, std::vector<QVector3D>& out_point_poses,
    std::map<QVector3D, std::pair<int, int>, CompareVectors>& out_point_to_element,
    std::map<QVector3D, HitPointInfo, CompareVectors>& out_point_hit_info,
    postbridge::PostCorpusQuery* corpusQuery)
{
    const mxr::postalg::SegmentMeshSnapshot snapshot = buildSegmentMeshSnapshot(
        frame_id, postRendQueryDataProxy, postModelRenderDataProxy, corpusQuery);
    const int cid0 = resolveContinuousId(realID0, postModelRenderDataProxy);
    const int cid1 = resolveContinuousId(realID1, postModelRenderDataProxy);

    std::vector<glm::vec3> point_poses;
    std::map<glm::vec3, std::pair<int, int>, mxr::postalg::CompareVec3> point_to_element;
    std::map<glm::vec3, mxr::postalg::SegmentHitPointInfo, mxr::postalg::CompareVec3> point_hit_info;
    auto alg = makeAlgorithm(EPSILON);
    alg.chooseNode(cid0, cid1, snapshot, out_ele_ids, point_poses, point_to_element, point_hit_info);
    out_point_poses.reserve(point_poses.size());
    for (const auto& p : point_poses)
        out_point_poses.push_back(toQt(p));
    // 键转换不改变字典序：两个比较器都是 x→y→z 逐分量比大小
    for (const auto& kv : point_to_element)
        out_point_to_element[toQt(kv.first)] = kv.second;
    for (const auto& kv : point_hit_info)
    {
        HitPointInfo info;
        info.triNodeCIds = kv.second.triNodeCIds;
        info.triNodeRIds = kv.second.triNodeRIds;
        info.bary = kv.second.bary;
        out_point_hit_info[toQt(kv.first)] = info;
    }
}

std::set<int> ZsTempRender::getIntersectedNodeIDs(
	int realID0,
	int realID1,
	int frame_id,
	mxr::IPostRendQueryDataProxy* postRendQueryDataProxy,
	mxr::IPostModelRenderDataProxy* postModelRenderDataProxy
)
{
	std::set<int> result;
	if (!postRendQueryDataProxy || !postModelRenderDataProxy)
		return result;

	const mxr::postalg::SegmentMeshSnapshot snapshot = buildSegmentMeshSnapshot(
		frame_id, postRendQueryDataProxy, postModelRenderDataProxy, nullptr);
	const int cid0 = resolveContinuousId(realID0, postModelRenderDataProxy);
	const int cid1 = resolveContinuousId(realID1, postModelRenderDataProxy);

	auto alg = makeAlgorithm(EPSILON);
	return alg.getIntersectedNodeIDs(cid0, cid1, snapshot);
}

std::vector<QVector3D> ZsTempRender::getIntersectedPoints(
	int realID0,
	int realID1,
	int frame_id,
	mxr::IPostRendQueryDataProxy* postRendQueryDataProxy,
	mxr::IPostModelRenderDataProxy* postModelRenderDataProxy
)
{
	std::vector<QVector3D> result;
	if (!postRendQueryDataProxy || !postModelRenderDataProxy)
		return result;

	std::vector<std::pair<int, int>> ele_ids;
	chooseNode(realID0, realID1, frame_id, postRendQueryDataProxy, postModelRenderDataProxy, ele_ids, result);
	return result;
}

IOFILE_NAMESPACE_END
