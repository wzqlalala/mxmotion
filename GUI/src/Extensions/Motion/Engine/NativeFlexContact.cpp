#include "NativeFlexContact.h"
#include "NativeCableTargets.h"
#include "NativeMotionRuntime.h"
#include "NativeMotionSolver.h"

#include "motion/physics/FlexibleContact.h"
#include "motion/physics/FlexBodyAuxRef.h"
#include "motion/solver/VariablesGenericDiagonalMass.h"
#include "motion/modal/ModalAssembly.h"

#include <limits>
#include <stdexcept>

namespace MotionOcc {
namespace {
namespace fc = motion::flex_contact;

[[noreturn]] void invalidSurface(const QString& message) {
    throw std::invalid_argument(message.toUtf8().constData());
}

std::string contactId(int id) { return "contacts."+std::to_string(id); }

fc::Mesh contactMesh(const std::vector<double>& xyz,const std::vector<int>& triangles) {
    if (xyz.empty() || xyz.size()%3 || triangles.empty() || triangles.size()%3)
        invalidSurface(QStringLiteral("缺少完整三角外表面，请检查柔性网格或实体绑定。"));
    fc::Mesh mesh;
    mesh.points_mm.reserve(xyz.size()/3);
    for (size_t i=0;i<xyz.size();i+=3)
        mesh.points_mm.emplace_back(xyz[i],xyz[i+1],xyz[i+2]);
    mesh.faces.reserve(triangles.size()/3);
    for (size_t i=0;i<triangles.size();i+=3)
        mesh.faces.push_back({{triangles[i],triangles[i+1],triangles[i+2]}});
    return mesh;
}

fc::SurfacePtr elasticSurface(const NativeFlexRuntime& runtime) {
    const auto& data=runtime.result;
    if (runtime.importedBody && !runtime.hasImportedTopology)
        invalidSurface(QStringLiteral("导入模态文件缺少可求解的外表面。请重新导出含表面连接和节点振型的模态文件。"));
    const int m=data.n_modes;
    if (!runtime.reducedDynamics || m<=0 || runtime.modalBasis.shapes.size()!=data.node_x0.size()*size_t(m))
        invalidSurface(QStringLiteral("缺少有效的表面平动振型，请检查缩减结果与保留阶数。"));
    auto mesh=contactMesh(data.node_x0,data.surface_tris);
    using Basis=Eigen::Matrix<double,Eigen::Dynamic,Eigen::Dynamic,Eigen::RowMajor>;
    // 两种来源的 shapes 均已按物理节点行号转到初始世界系，不再按源编号索引。
    mesh.shapes=Eigen::Map<const Basis>(runtime.modalBasis.shapes.data(),data.node_x0.size(),m);
    fc::Modes modes;
    if (auto body=runtime.importedBody) {
        modes.variables=&body->ModalVariables();
        modes.offset=[body]() {return body->GetOffset_w()+6;};
        modes.q=[body]() {return body->GetModalAmplitudes();};
        modes.qdot=[body]() {return body->GetModalVelocities();};
        return fc::makeSurface(body,mesh,modes);
    }
    auto assembly=data.assembly;
    if (!assembly || data.interface_bodies.size()!=1 || !data.interface_bodies.front())
        invalidSurface(QStringLiteral("柔性接触需要单一参考体，请使用共用参考体或导入带外表面的模态文件。"));
    modes.variables=ModalVariablesOf(*assembly);
    if (!modes.variables)
        invalidSurface(QStringLiteral("柔性体没有可承载的模态坐标，请重新缩减。"));
    modes.offset=[assembly]() {return assembly->GetOffset_w()+assembly->GetN_boundary_coords_w();};
    modes.q=[assembly]() {return assembly->Get_modal_q();};
    modes.qdot=[assembly]() {return assembly->Get_modal_q_dt();};
    return fc::makeSurface(data.interface_bodies.front(),mesh,modes);
}

fc::Parameters parameters(const QJsonObject& o) {
    fc::Parameters p;
    p.stiffness_mN_mm_n=o.value("stiffness").toDouble(100000.)*1000.;
    p.exponent=o.value("forceExponent").toDouble(1.5);
    p.damping_mNs_mm=o.value("materialDamping").toDouble(.05)*1000.;
    p.fullDepth_mm=o.value("penetrationDepth").toDouble(.1);
    if (o.value("frictionEnabled").toBool(false)) {
        p.muStatic=o.value("staticFriction").toDouble(.3);
        p.muDynamic=o.value("dynamicFriction").toDouble(.2);
        p.transition_mm_s=o.value("stictionVelocity").toDouble(1.);
        p.sliding_mm_s=o.value("frictionVelocity").toDouble(10.);
    }
    const auto side=o.value("flexSampling").toString("Balanced");
    if (side=="Action") p.sampling=fc::Sampling::Action;
    if (side=="Base") p.sampling=fc::Sampling::Base;
    return p;
}

void requireDynamic(const NativeMotionInput& input) {
    const auto scenario=input.document.entity("scenarios",input.scenario.id);
    if (scenario.value("analysisType").toString("Dynamic")!="Dynamic")
        invalidSurface(QStringLiteral("接触使用变形表面，请在求解方案中选择动力学分析。"));
}

} // namespace

void buildFlexContacts(NativeMotionSystem& system,const NativeMotionInput& input,
                       const std::vector<NativeFlexRuntime>& runtimes) {
    const auto& doc=input.document;
    std::map<int,fc::SurfacePtr> rigid;
    auto surface=[&](int id) -> fc::SurfacePtr {
        const auto found=system.flexibleSurfaces.find(id);
        if (found!=system.flexibleSurfaces.end()) return found->second;
        if (rigid.count(id)) return rigid.at(id);
        for (const auto& flex:runtimes) if (flex.bodyId==id) {
            auto result=elasticSurface(flex);
            system.flexibleSurfaces.emplace(id,result);
            return result;
        }
        if (usesFlexibleBody(doc,id))
            invalidSurface(QStringLiteral("运动体 %1 缺少本次柔性求解结果，请检查材料、支承和模态。").arg(id));
        const auto it=system.nativeBodies.find(id);
        if (it==system.nativeBodies.end() || !it->second || !input.geometry || !input.geometry->bodyMeshes.count(id))
            invalidSurface(QStringLiteral("运动体 %1 没有实体接触面，请检查零件绑定。").arg(id));
        const auto& source=input.geometry->bodyMeshes.at(id);
        auto mesh=contactMesh(source.nodes,source.triangles);
        // 刚体接触网格以质量中心为原点。与两种柔性网格统一在施加初始姿态前取基准。
        const auto& body=it->second;
        for (auto& v:mesh.points_mm) v=body->GetPos().eigen()+body->GetA()*v;
        auto result=fc::makeSurface(body,mesh);
        rigid.emplace(id,result);
        return result;
    };

    for (const auto& v:doc.collection("contacts")) {
        const auto row=v.toObject();
        if (!row.value("enabled").toBool(true) || !isFlexContact(doc,row)) continue;
        const int id=row.value("id").toInt();
        const int a=row.value("actionBodyId").toInt(-1),b=row.value("baseBodyId").toInt(-1);
        try {
            requireDynamic(input);
            const QString problem=flexContactIssue(row);
            if (!problem.isEmpty()) invalidSurface(problem);
            auto action=surface(a);
            auto base=surface(b);
            fc::addPair(system,contactId(id),action,base,parameters(row));
        } catch (const std::exception& e) {
            invalidSurface(QStringLiteral("接触 %1（运动体 %2 与 %3）%4").arg(id).arg(a).arg(b).arg(QString::fromUtf8(e.what())));
        }
    }
    for (const auto& v:doc.collection("flexibleCables")) {
        const auto row=v.toObject();
        if (!row.value("enabled").toBool(true) || !row.value("contactEnabled").toBool()) continue;
        for (const auto* group:{"autoFlexBodies","importedMnfBodies"})
            for (const auto& item:doc.collection(QLatin1String(group))) {
                const auto flex=item.toObject();
                const int id=flex.value("targetBodyId").toInt(-1);
                if (!flex.value("enabled").toBool(true) || !cableUsesContactBody(row,id)) continue;
                try {
                    requireDynamic(input);
                    surface(id);
                } catch (const std::exception& e) {
                    invalidSurface(QStringLiteral("线缆 %1 的接触体 %2 %3").arg(row.value("id").toInt()).arg(id).arg(QString::fromUtf8(e.what())));
                }
            }
    }
}

void appendFlexContactResults(const NativeMotionSystem& system,const NativeMotionInput& input,RigidResult& result) {
    const size_t n=result.frames.size();
    for (const auto& v:input.document.collection("contacts")) {
        const auto o=v.toObject();
        if (!o.value("enabled").toBool(true) || !isFlexContact(input.document,o)) continue;
        const int id=o.value("id").toInt();
        const auto history=[&](const std::string& key,const char* unit) -> const motion::ScalarChannelHistory& {
            const auto* h=system.FindChannelResult(contactId(id)+"."+key);
            if (!h || h->unit!=unit || h->data.size()<n)
                invalidSurface(QStringLiteral("接触 %1 的结果分量或单位不完整。").arg(id));
            for (size_t i=0;i<n;++i)
                if (std::abs(h->data[i].time-result.frames[i].seconds)>1.e-10*std::max(1.,std::abs(result.frames[i].seconds)))
                    invalidSurface(QStringLiteral("接触 %1 的采样时刻与运动结果不匹配。").arg(id));
            return *h;
        };
        const auto& valid=history("ActivePoints","1").data;
        auto add=[&](const char* key,const char* from,const char* name,const char* unit,double scale,
                     int components=1,bool requiresPoint=false) {
            ResultChannel out{"contacts",id,name,unit,components,{}};
            out.values.resize(n*components);
            for (int j=0;j<components;++j) {
                std::string ref=key;
                if (components==3) {ref+="."; ref+="XYZ"[j];}
                const auto& values=history(ref,from).data;
                for (size_t i=0;i<n;++i)
                    out.values[i*components+j]=requiresPoint && valid[i].value==0.
                        ?std::numeric_limits<double>::quiet_NaN():scale*values[i].value;
            }
            result.channels.push_back(std::move(out));
        };
        add("NormalForce_mN","mN","NormalForce","N",.001);
        add("FrictionForce_mN","mN","FrictionForce","N",.001);
        add("Penetration_mm","mm","Penetration","mm",1.);
        add("ContactForce_mN","mN","ContactForce","N",.001,3);
        add("TangentForce_mN","mN","TangentForce","N",.001,3);
        add("ActivePoints","1","ActivePoints","1",1.);
        add("Point_mm","mm","ContactPoint","mm",1.,3,true);
        add("Normal","1","ContactNormal","1",1.,3,true);
        add("ElasticA_mm","mm","ContactDisplacementA","mm",1.,3,true);
        add("ElasticB_mm","mm","ContactDisplacementB","mm",1.,3,true);
        add("Slip_mm_s","mm/s","SlipSpeed","mm/s",1.,1,true);
        add("Loss_mNmm_s","mN*mm/s","ContactLossPower","W",1.e-6);
        add("Power_mNmm_s","mN*mm/s","ContactPower","W",1.e-6);
        add("ElasticEnergy_mNmm","mN*mm","ContactElasticEnergy","J",1.e-6);
    }
}
} // namespace MotionOcc
