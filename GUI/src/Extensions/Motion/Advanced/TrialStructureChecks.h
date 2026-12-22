#pragma once
#pragma execution_character_set("utf-8")

#include "mMotionLoadCaseGenerator.h"
#include "mViewportModelManager.h"
#include "mViewportModel.h"
#include "mMeshData.h"
#include "mModelData.h"
#include "MotionModelStore.h"
#include "mConnectorManager.h"
#include "mConnectorFlexible.h"
#include "mCaseManager.h"
#include "mLoadConcentration.h"
#include "mLoadTorque.h"
#include "mSetManager.h"
#include "mMapRelationManager.h"
#include "mMixSet.h"

namespace MxMotionExt::Trial {
// 仅在独立试验进程的临时工程中运行，无文件保存。直接检查当前宿主的节点、连接、力和力矩对象。
template<class Test> inline void checkReceivingNodes(Test test)
{
    using namespace MxFunctions;
    using Generator=MechMainWindow::mMotionLoadCaseGenerator;
    if (!getCVM || !getCVM->getModelData()) {test(false,"结构试验模型",{});return;}
    auto model=MxMotionExt::mxMotionModel(getCVM->getModelData());
    auto* mesh=model->getMeshData();
    if (!mesh) {test(false,"接收模型网格",{});return;}
    auto& cases=model->template getManager<MechCaseData::mCaseManager>(Physical_Case);
    auto& conns=model->template getManager<MechConnectorData::mConnectorManager>(Physical_Connector);
    const std::vector<QVector3D> p{{0,0,0},{40,0,0},{40,20,0},{0,20,0},{20,0,0},{30,0,0}};
    auto ids=mesh->createNodes(p);
    test(ids.size()==p.size(),"建立带有共边的接收节点",QString::number(ids.size()));
    if (ids.size()!=p.size()) return;
    const auto nodeIds=mesh->getAllNodesID();
    bool coordinates=true;
    for (std::size_t i=0;i<ids.size();++i)
        coordinates=coordinates && nodeIds.count(ids[i]) && (mesh->getVectorById(ids[i])-p[i]).length()<.0001;
    test(coordinates,"节点全局编号及三维坐标",QString("节点 %1 至 %2，共 %3").arg(ids.front()).arg(ids.back()).arg(nodeIds.size()));
    if (!coordinates) return;

    QVector<Generator::GenJoint> joints{{0,"铰接支座",{9,-7,2}},{1,"导轮",{12,-8,1}}};
    QVector<Generator::GenCase> step{{"t0",0.,{{0,{100,0,-1000},{20,-70,10}},{1,{0,1,1},{0,0,0}}}},
                                      {"t1",.04,{{0,{0,0,1000},{-10,0,20}}}}};
    const auto beforeConns=model->getAllPhyID(Physical_Connector);
    auto& sets=model->template getManager<MechSetData::mSetManager>(Physical_Set);
    const auto beforeSets=sets.getAllSetID(true);
    const auto beforeCases=cases.getAllCaseID();
    const auto beforeLoads=cases.getAllLoadID();
    const auto beforeLinks=mesh->getConnectNodes();
    const auto noChange=[&] {
        return model->getAllPhyID(Physical_Connector)==beforeConns && sets.getAllSetID(true)==beforeSets &&
               cases.getAllCaseID()==beforeCases && cases.getAllLoadID()==beforeLoads &&
               mesh->getAllNodesID()==nodeIds && mesh->getConnectNodes()==beforeLinks;
    };
    QMap<int,QVector<int>> map;
    map.insert(0,{ids[0],ids[1],ids[2],ids[0],ids[2],ids[3]});
    map.insert(1,{ids[0],ids[4],ids[5]});
    int nc=0,nl=0,nr=0;
    QString issue;
    const auto submit=[&] {return Generator::generateForNodes(joints,step,map,issue,&nc,&nl,&nr);};
    bool ok=submit();
    test(!ok && issue.contains("共线") && !nc && !nl && !nr && noChange(),"第二连接共线，第一连接不残留",issue);
    if (ok) return;
    map[1]={ids[0],ids[2],-1};
    ok=submit();
    test(!ok && issue.contains("不存在") && noChange(),"承载节点失效不建半个工况",issue);
    if (ok) return;
    joints.removeLast();map.remove(1);
    step.front().loads[0].torque.setY(std::numeric_limits<float>::quiet_NaN());
    ok=submit();
    test(!ok && noChange(),"载荷异常不留参考点",issue);
    if (ok) return;
    step.front().loads[0].torque.setY(-70);
    ok=submit();
    test(ok && nc==2 && nl==4 && nr==1,"两个时刻和四个载荷共用一个连接",issue);
    if (!ok) return;
    bool nodesOk=false,dirs=false;
    int referenceId=-1;
    for (int id:model->getAllPhyID(Physical_Connector)) {
        if (std::find(beforeConns.begin(),beforeConns.end(),id)!=beforeConns.end()) continue;
        const auto c=std::dynamic_pointer_cast<ConnectorData::mConnectorFlexible>(conns.getConnectorData(id));
        if (!c || c->subnodes_.size()!=1) continue;
        const auto nid=c->subnodes_.front().second.result_id;
        referenceId=nid;
        const auto ref=mesh->getVectorById(nid);
        nodesOk=c->mainnodes_.size()==4 && (ref-joints.front().actionPoint).length()<1.e-5 && mesh->getConnectNodes().count(nid);
        dirs=c->degreeoffreedom_main==QSet<QString>{"1","2","3"} &&
             c->degreeoffreedom_sub==QSet<QString>{"1","2","3","4","5","6"};
    }
    const auto afterSets=sets.getAllSetID(true);
    test(nodesOk,"共边去重并保留节点位置",QString("参考点 %1").arg(referenceId));
    test(afterSets.size()==beforeSets.size()+1,"仅新增一个参考节点集",
         QString("含自动集合 %1 → %2").arg(beforeSets.size()).arg(afterSets.size()));
    std::set<int> linkedSets;
    int loadCount=0;
    test(dirs,"承载节点三向平移，参考节点六自由度",{});
    bool preserved=false,opposite=false,lever=false;
    for (int id:cases.getAllLoadID()) {
        if (std::find(beforeLoads.begin(),beforeLoads.end(),id)!=beforeLoads.end()) continue;
        const auto raw=cases.getLoadData(id);
        ++loadCount;
        linkedSets.insert(model->getMapRelationManager().template getMapRelation<int>({Physical_Load,id},Physical_Set));
        if (auto force=std::dynamic_pointer_cast<MechCaseData::mLoadConcentration>(raw)) {
            preserved|=force->F1_==100 && force->F2_==0 && force->F3_==-1000;
            opposite|=force->F1_==0 && force->F2_==0 && force->F3_==1000;
        }
        if (auto m=std::dynamic_pointer_cast<MechCaseData::mLoadTorque>(raw))
            lever|=m->M1_==20 && m->M2_==-70 && m->M3_==10;
    }
    bool linked=false;
    if (linkedSets.size()==1 && std::find(afterSets.begin(),afterSets.end(),*linkedSets.begin())!=afterSets.end()) {
        if (auto* mix=dynamic_cast<MechSetData::mMixSet*>(sets.getSetData(*linkedSets.begin()))) {
            const auto ids=mix->getMixSetData()[MxFunctions::SetType::Node];
            linked=ids.size()==1 && ids.front().result_id==referenceId;
        }
    }
    test(linked && loadCount==4,"两步载荷全部关联同一参考节点",QString("载荷 %1，关联节点集 %2").arg(loadCount).arg(linkedSets.size()));
    test(preserved && opposite && lever,"保留 100 N 剪力、正负 1000 N 法向力和三向力矩",
        QString("%1 %2 %3").arg(preserved).arg(opposite).arg(lever));
}
} // namespace MxMotionExt::Trial
