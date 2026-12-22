
#include "mMotionLoadCaseGenerator.h"
#include "MotionModelStore.h"
#include "MotionWorkbenchSignals.h"

#include "mViewportModelManager.h"
#include "mViewportModel.h"
#include "mMeshData.h"
#include "mMechGlobalSignals.h"
#include "mGlobalSignals.h"

#include "mModelData.h"
#include "mConnectorManager.h"
#include "mConnectorFlexible.h"
#include "mLoadConcentration.h"
#include "mLoadTorque.h"
#include "mCaseManager.h"
#include "mCaseImplicitLinearStatic.h"
#include "mMapRelationManager.h"
#include "mMixSet.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <memory>
#include <set>
#include <unordered_map>

using namespace MxFunctions;

namespace MechMainWindow
{
    namespace {
    using Generator=mMotionLoadCaseGenerator;
    using GenJoint=Generator::GenJoint;
    using GenCase=Generator::GenCase;
    using Node=RenderPickResultData;

    bool finitePoint(const QVector3D& p) {
        return std::isfinite(p.x()) && std::isfinite(p.y()) && std::isfinite(p.z());
    }

    // 平移自由度传递三个力矩，至少要有三个不同且不共线的受载节点。
    bool canReactMoments(const std::vector<QVector3D>& nodes) {
        if (nodes.size()<3) return false;
        std::array<double,3> axis{};
        const auto delta=[&](const QVector3D& p) {
            return std::array<double,3>{double(p.x())-nodes[0].x(),double(p.y())-nodes[0].y(),double(p.z())-nodes[0].z()};
        };
        double span=0.;
        for (const auto& node:nodes) {
            if (!finitePoint(node)) return false;
            const auto v=delta(node);
            const double length=std::hypot(v[0],v[1],v[2]);
            if (length>span) {span=length;axis=v;}
        }
        if (!(span>0.)) return false;
        for (const auto& node:nodes) {
            const auto v=delta(node);
            const double area=std::hypot(axis[1]*v[2]-axis[2]*v[1],
                                         axis[2]*v[0]-axis[0]*v[2],axis[0]*v[1]-axis[1]*v[0]);
            if (area>32.*std::numeric_limits<float>::epsilon()*span*span) return true;
        }
        return false;
    }

    bool generateResolved(const QVector<GenJoint>& joints,const QVector<GenCase>& rawCases,
        const QMap<int,QVector<int>>& bindings,bool byNode,QString& error,
        int* nCases,int* nLoads,int* nRbe3)
    {
        if (nCases) *nCases=0;
        if (nLoads) *nLoads=0;
        if (nRbe3) *nRbe3=0;
        error.clear();
        if (joints.isEmpty() || rawCases.isEmpty()) {
            error=QStringLiteral("没有可生成的工况数据。");return false;
        }
        if (!getCVM || !getCVM->getModelData()) {
            error=QStringLiteral("当前没有打开的模型。");return false;
        }
        auto modelData=MxMotionExt::mxMotionModel(getCVM->getModelData());
        auto* meshData=modelData->getMeshData();
        if (!meshData) {error=QStringLiteral("当前模型没有网格。");return false;}

        // 先对全部连接预检，不能一边建参考节点一边发现后续几何面没有网格。
        QMap<int,std::vector<Node>> clouds;
        std::vector<QVector3D> origins;
        std::set<int> occupied;
        const auto existing=byNode?meshData->getAllNodesID():std::set<int>{};
        for (const auto& j:joints) {
            if (j.jointId<0 || clouds.contains(j.jointId) || !finitePoint(j.actionPoint)) {
                error=QStringLiteral("运动副编号重复或参考点无效。");return false;
            }
            auto& cloud=clouds[j.jointId];
            std::set<int> seen;
            std::vector<QVector3D> positions;
            for (int id:bindings.value(j.jointId)) {
                if (id<0 || (byNode && !existing.count(id))) {
                    error=QStringLiteral("运动副 %1 的承载对象 %2 不存在。").arg(j.name).arg(id);return false;
                }
                if (!byNode && !occupied.insert(id).second) {
                    error=QStringLiteral("承载面 %1 重复，请核对运动副的选面。").arg(id);return false;
                }
                const auto nodes=byNode?std::vector<Node>{Node(id,-1,-1)}:meshData->getNodeByGeoFace(id);
                if (nodes.empty()) {
                    error=QStringLiteral("运动副 %1 的面 %2 没有网格节点。").arg(j.name).arg(id);return false;
                }
                for (const auto& node:nodes) {
                    if (node.result_id<0) {error=QStringLiteral("无效的承载节点。");return false;}
                    if (!seen.insert(node.result_id).second) continue;
                    cloud.push_back(node);
                    positions.push_back(byNode?meshData->getVectorById(node.result_id):meshData->getVectorById(node));
                }
            }
            if (!canReactMoments(positions)) {
                error=QStringLiteral("运动副 %1 至少需要三个不共线的承载节点，才能传递三向力矩。").arg(j.name);return false;
            }
            origins.push_back(j.actionPoint);
        }
        QVector<GenCase> cases;
        QSet<int> contributing;
        for (const auto& input:rawCases) {
            if (!std::isfinite(input.timeSeconds) || input.timeSeconds<0.) {
                error=QStringLiteral("载荷时刻无效。");return false;
            }
            GenCase filtered;
            filtered.name=input.name;
            filtered.timeSeconds=input.timeSeconds;
            QSet<int> included;
            for (const auto& load:input.loads) {
                if (!clouds.contains(load.jointId)) continue;
                if (included.contains(load.jointId) || !finitePoint(load.force) || !finitePoint(load.torque)) {
                    error=QStringLiteral("同一工况含重复载荷或非有限分量。");return false;
                }
                included.insert(load.jointId);
                contributing.insert(load.jointId);
                filtered.loads.push_back(load);
            }
            if (!filtered.loads.isEmpty()) cases.push_back(filtered);
        }
        if (cases.isEmpty() || contributing.size()!=clouds.size()) {
            error=QStringLiteral("所选运动副中存在没有载荷记录的连接，请重新选择。");return false;
        }

        auto& connectorMgr = MxMotionExt::mxMotionModel(modelData)->getManager<MechConnectorData::mConnectorManager>(Physical_Connector);
        auto& caseMgr = MxMotionExt::mxMotionModel(modelData)->getManager<MechCaseData::mCaseManager>(Physical_Case);
        auto& setMgr = MxMotionExt::mxMotionModel(modelData)->getManager<MechSetData::mSetManager>(Physical_Set);
        auto& mapMgr = MxMotionExt::mxMotionModel(modelData)->getMapRelationManager();

        // ---- 唯一命名：收集现有名字，生成时自动避让（重名则追加序号后缀） ----
        QSet<QString> existNames;
        for (int id : MxMotionExt::mxMotionModel(modelData)->getAllPhyID(Physical_Case)) {
            if (auto* c = caseMgr.getCaseData(id)) existNames.insert(c->getCaseName());
        }
        for (int id : caseMgr.getAllLoadID()) {
            auto l = caseMgr.getLoadData(id);
            if (l) existNames.insert(l->getLoadName());
        }
        for (int id : MxMotionExt::mxMotionModel(modelData)->getAllPhyID(Physical_Connector)) {
            auto cn = connectorMgr.getConnectorData(id);
            if (cn) existNames.insert(cn->getConnectorName());
        }
        for (int id : setMgr.getAllSetID(true)) {
            auto* s = MxMotionExt::mxMotionModel(modelData)->getManager<MechSetData::mSetManager>(Physical_Set).getSetData(id);
            if (s) existNames.insert(s->getSetName());
        }
        auto makeUnique = [&existNames](const QString& base) {
            if (!existNames.contains(base)) { existNames.insert(base); return base; }
            for (int i = 2; ; ++i) {
                const QString cand = QStringLiteral("%1_%2").arg(base).arg(i);
                if (!existNames.contains(cand)) { existNames.insert(cand); return cand; }
            }
        };

        int generatedCases=0,generatedLoads=0;
        QMap<int,int> jointRefNode;
        std::vector<int> referenceNodes,connectorIds,caseIds,setIds;
        bool registered=false;
        auto undo=[&] {
            for (int id:caseIds) {
                for (int load:caseMgr.getAllLoadID(id)) mapMgr.deleteMapRelation({Physical_Load,load});
                caseMgr.deleteAllLoad(id);
                caseMgr.deleteCase(id);
            }
            for (int id:setIds) setMgr.deleteSet(id);
            for (int id:connectorIds) connectorMgr.deleteConnector(id);
            if (registered) meshData->deleteConnectNodes(referenceNodes);
            if (!referenceNodes.empty()) meshData->deleteTempNodeVertex(referenceNodes);
        };
        try {
            // 实体网格以面节点的平移自由度分配六个广义分量。参考节点保留 1–6。
            // 力和力偶同时作用在声明的作用点，不把斜向或偏心的力改为均布压力。
            referenceNodes=meshData->createNodes(origins);
            if (referenceNodes.size()!=origins.size() ||
                std::any_of(referenceNodes.begin(),referenceNodes.end(),[](int id) {return id<0;}) ||
                std::set<int>(referenceNodes.begin(),referenceNodes.end()).size()!=origins.size()) {
                referenceNodes.erase(std::remove_if(referenceNodes.begin(),referenceNodes.end(),[](int id){return id<0;}),
                                     referenceNodes.end());
                throw QStringLiteral("参考节点创建失败。");
            }
            for (int i=0;i<joints.size();++i) {
                const auto& j=joints.at(i);
                const int ref=referenceNodes.at(i);
                auto conn=std::make_shared<ConnectorData::mConnectorFlexible>(connectorMgr.createID(),
                    Connector_Flexible,makeUnique(QStringLiteral("RBE3_J%1").arg(j.jointId)));
                conn->way_=1;
                conn->singleweight_=1;
                conn->degreeoffreedom_main={QStringLiteral("1"),QStringLiteral("2"),QStringLiteral("3")};
                conn->degreeoffreedom_sub={QStringLiteral("1"),QStringLiteral("2"),QStringLiteral("3"),
                                           QStringLiteral("4"),QStringLiteral("5"),QStringLiteral("6")};
                conn->subnodes_.push_back({PickDataType::Node,Node(ref,-1,-1)});
                for (const auto& node:clouds[j.jointId]) conn->mainnodes_.push_back({PickDataType::Node,node});
                modelData->addPhysicalFieldP(conn);
                connectorIds.push_back(conn->getConnectorId());
                jointRefNode.insert(j.jointId,ref);
            }
            meshData->appendConnectNodes(referenceNodes);
            registered=true;
            QMap<int,int> refSets;
            int caseSeq = 0;
            for (const auto& lc : cases) {
                ++caseSeq;
                const int caseId = caseMgr.createID();
                auto* caseData = new MechCaseData::mCaseImplicitLinearStatic(caseId, ImplicitLinearStatic);
                // 工况名用 ASCII 且避让重名（MB_<序号>_t<时刻>[_n]）
                const QString caseName = makeUnique(QStringLiteral("MB_%1_t%2s")
                    .arg(caseSeq).arg(lc.timeSeconds, 0, 'g', 13));
                caseData->setCaseName(caseName);
                // 惯性释放自动开启（多体反力在固定模型上不一定自平衡，需惯性释放约束刚体）
                caseData->_inertiaRelief = QStringLiteral("自动开启");
                MxMotionExt::mxMotionModel(modelData)->addPhysicalField<MechCaseData::mCaseBase>(caseData);
                caseIds.push_back(caseId);
                ++generatedCases;

                for (const auto& load : lc.loads) {
                    const int refNode = jointRefNode.value(load.jointId, -1);
                    if (refNode < 0) continue;   // 该副未绑定，跳过
                    // 载荷名用 ASCII：MB<序号>_J<副id>_<时刻>_F/T，唯一可辨
                    const QString baseName = QStringLiteral("MB%1_J%2_t%3s")
                        .arg(caseSeq).arg(load.jointId).arg(lc.timeSeconds, 0, 'g', 13);

                    const QVector3D& F = load.force;

                    auto ensureRefNodeSet = [&]() -> int {
                        if (refSets.contains(refNode)) return refSets.value(refNode);
                        const int refNodeSetId=setMgr.createID();
                        auto* nset = new MechSetData::mMixSet(refNodeSetId, MxFunctions::SetType::Mix,
                                                              makeUnique(QStringLiteral("REF_%1").arg(baseName)), true);
                        std::unordered_map<MxFunctions::SetType, std::vector<RenderPickResultData>> ndata;
                        ndata[MxFunctions::SetType::Node] = { RenderPickResultData(refNode, -1, -1) };
                        nset->setMixSetData(ndata);
                        MxMotionExt::mxMotionModel(modelData)->addPhysicalField<MechSetData::mSetBase>(nset);
                        setIds.push_back(refNodeSetId);
                        refSets.insert(refNode,refNodeSetId);
                        return refNodeSetId;
                    };
                    if (F.x()!=0 || F.y()!=0 || F.z()!=0) {
                        auto force = std::make_shared<MechCaseData::mLoadConcentration>(
                            caseMgr.createLoadID(), LOAD_FORCE,
                            makeUnique(QStringLiteral("%1_F").arg(baseName)));
                        force->F1_ = F.x();
                        force->F2_ = F.y();
                        force->F3_ = F.z();
                        caseMgr.AddLoadData(force, caseId);
                        mapMgr.appendMapRelation(
                            { Physical_Load, force->getLoadId() },
                            { Physical_Set, ensureRefNodeSet() });
                        ++generatedLoads;
                    }
                    if (load.torque.x()!=0 || load.torque.y()!=0 || load.torque.z()!=0) {
                        auto torque = std::make_shared<MechCaseData::mLoadTorque>(
                            caseMgr.createLoadID(), LOAD_TORQUE,
                            makeUnique(QStringLiteral("%1_T").arg(baseName)));
                        torque->M1_ = load.torque.x();
                        torque->M2_ = load.torque.y();
                        torque->M3_ = load.torque.z();
                        caseMgr.AddLoadData(torque, caseId);
                        mapMgr.appendMapRelation(
                            { Physical_Load, torque->getLoadId() },
                            { Physical_Set, ensureRefNodeSet() });
                        ++generatedLoads;
                    }
                }
            }
        } catch (const QString& issue) {
            undo();error=issue;return false;
        } catch (const std::exception& ex) {
            undo();error=QStringLiteral("无法建立结构载荷。%1").arg(QString::fromUtf8(ex.what()));return false;
        }
        getCVM->updateAllMeshModelOperate(mxr::ModelOperateEnum::AddOrDeleteTempNode);
        for (int id:connectorIds)
            emit MechCommon::mMechGlobalSignals::getInstance()->createUpdateConnectorSig(true,id);
        emit mGlobalSignals::getInstance()->updateModelTree();
        if (nCases) *nCases=generatedCases;
        if (nLoads) *nLoads=generatedLoads;
        if (nRbe3) *nRbe3=jointRefNode.size();
        return true;
    }
    } // namespace

    bool mMotionLoadCaseGenerator::generate(const QVector<GenJoint>& joints,const QVector<GenCase>& cases,
            const QMap<int,QVector<int>>& faces,QString& error,int* nCases,int* nLoads,int* nRbe3)
    {
        return generateResolved(joints,cases,faces,false,error,nCases,nLoads,nRbe3);
    }

    bool mMotionLoadCaseGenerator::generateForNodes(const QVector<GenJoint>& joints,const QVector<GenCase>& cases,
            const QMap<int,QVector<int>>& nodes,QString& error,int* nCases,int* nLoads,int* nRbe3)
    {
        return generateResolved(joints,cases,nodes,true,error,nCases,nLoads,nRbe3);
    }
}
