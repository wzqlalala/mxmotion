#pragma once

#include "motion/fea/CableCenterline.h"
#include "motion/fea/CableContact.h"
#include "motion/fea/CableSection.h"
#include "motion/fea/ElementCurvedCable.h"
#include "motion/fea/BeamSectionEuler.h"
#include "motion/fea/ElementBeamEuler.h"
#include "motion/fea/LinkDirFrame.h"
#include "motion/fea/LinkPointFrame.h"
#include "motion/fea/Mesh.h"
#include "motion/fea/NodeFEAxyzrot.h"
#include "motion/physics/LinkMate.h"
#include "motion/physics/System.h"

#include <limits>
#include <memory>
#include <set>
#include <string>
#include <utility>

namespace motion {
namespace fea {

// 按节点装配。未列入的节点自由，非固夹的连接只约束位置。
// 每根线可绑定多具夹具，夹具被加入系统后与刚体、线缆一起积分。
struct CableMount {
    int nodeIndex = 0;
    std::shared_ptr<MotionBody> body;
    bool clamped = true;
    int waypoint = -1;
    double materialStationMm = 0.;
    MotionVector<> localPoint{0.,0.,0.};
    std::shared_ptr<MotionLinkMateGeneric> mateLink;
    std::shared_ptr<MotionLinkPointFrame> pointLink;
    std::shared_ptr<MotionLinkDirFrame> directionLink;
};

struct CableLineDefinition {
    std::vector<MotionVector<>> nodesMm;
    CableFrameOptions frame;
    CableSection section = makeCableSection(CableSectionInput{});
    bool useAncf = false;
    bool straightReference = false;
    double restLengthMm = 0.;   // 0 取安装弦长之和
    std::vector<double> elementScale;
    double rayleighAlphaPerS = 0.;
    double rayleighBetaS = 0.;
    std::vector<CableMount> mounts;
    std::shared_ptr<CableContactSet> contact;
};

// 只含当前中心线状态。可用于下游几何离散，不含图形网格、颜色或文档数据。
struct CableLineState {
    std::vector<MotionVector<>> positionsMm;
    std::vector<MotionQuaternion<>> rotations;
    std::vector<double> nodeStressMPa;
};

// 共旋梁的轴向变形只取两端相对变化。在长线缆偏离原点时，
// 先分别旋转全局坐标再相减会把刚体平移的舍入误差放大为内力。
class MotionElementCableBeam final : public MotionElementBeamEuler {
  public:
    void GetStateBlock(MotionVectorDynamic<>& state) override {
        MotionElementBeamEuler::GetStateBlock(state);
        const auto a=GetNodeA(), b=GetNodeB();
        const auto span=b->Frame().GetPos()-a->Frame().GetPos();
        const auto initial=b->GetX0().GetPos()-a->GetX0().GetPos();
        const double extension=(span-initial).Dot(span+initial)/(span.Length()+initial.Length());
        // 两端采用同一局部原点。共旋坐标的 X 轴与当前弦重合，Y、Z 相对位移恒为零。
        state.segment(0,3).setZero();
        state.segment(6,3).setZero();
        state(6)=extension;
    }
    void EvaluateSectionDisplacement(double eta,MotionVector<>& u,MotionVector<>& rot) override {
        MotionElementBeamEuler::EvaluateSectionDisplacement(eta,u,rot);
        // 截面位移和空间位置保留首节点的刚体运动。
        u+=GetAbsoluteRotation().RotateBack(GetNodeA()->Frame().GetPos())
            -GetRefRotation().RotateBack(GetNodeA()->GetX0().GetPos());
    }
};

class MotionCableLine {
  public:
    static std::shared_ptr<MotionCableLine> Install(MotionSystem& system, const CableLineDefinition& data) {
        auto line=std::make_shared<MotionCableLine>();
        line->assemble(system,data);
        return line;
    }

    const std::vector<CableMount>& Mounts() const {return bindings;}
    const std::shared_ptr<MotionMesh>& Mesh() const {return mesh;}
    const CableSection& Section() const {return props;}
    double RestLengthMm() const {return restLengthMm;}
    bool IsAncf() const {return useAncf;}
    bool HasContact() const {return bool(contact);}

    // 接受子步前检查内部自由度的数量级。它不替代工程应变或强度判据。
    struct StateCheck {
        int invalidNode = -1;
        double chordSumMm = 0.;
        bool excessiveStretch = false;
    };

    StateCheck CheckState() const {
        StateCheck check;
        MotionVector<> previous;
        int n=0;
        auto append=[&](const MotionVector<>& pos,const MotionVector<>& velocity) {
            if (!(pos.Length()<=1.e12 && velocity.Length()<=1.e10)) {
                check.invalidNode=n;
                return false;
            }
            if (n++) check.chordSumMm+=(pos-previous).Length();
            previous=pos;
            return true;
        };
        for (const auto& node:eulerNodes)
            if (!append(node->Frame().GetPos(),node->Frame().GetPos_dt())) return check;
        for (const auto& node:ancfNodes)
            if (!append(node->GetPos(),node->GetPos_dt())) return check;
        check.excessiveStretch=restLengthMm>0. && check.chordSumMm>10.*restLengthMm;
        return check;
    }

    // 以系统的当前接受状态求截面力和曲率。对同一状态重复读取不累加。
    CableLineOutput Sample(double timeS, CableLineState* state=nullptr) const;
    CableBend Bend() const {
        CableLineState current;
        return centerline(current,nullptr);
    }

  private:
    bool useAncf = false;
    double restLengthMm = 0.;
    CableSection props;
    std::shared_ptr<MotionMesh> mesh;
    std::vector<std::shared_ptr<MotionNodeFEAxyzrot>> eulerNodes;
    std::vector<std::shared_ptr<MotionElementBeamEuler>> eulerElems;
    std::vector<std::shared_ptr<MotionNodeFEAxyzD>> ancfNodes;
    std::vector<std::shared_ptr<MotionElementCurvedCable>> ancfElems;
    std::vector<CableMount> bindings;
    std::shared_ptr<CableContactSet> contact;

    void assemble(MotionSystem& system, const CableLineDefinition& data);
    CableBend centerline(CableLineState& state,std::vector<CableArcSample>* arcs) const;
};

inline void MotionCableLine::assemble(MotionSystem& system,const CableLineDefinition& data) {
    const auto& pts=data.nodesMm;
    const int nodeCount=int(pts.size()), elemCount=nodeCount-1;
    useAncf=data.useAncf;
    props=data.section;
    const auto rayleighAlpha=data.rayleighAlphaPerS, rayleighBeta=data.rayleighBetaS;
    const bool straightReference=data.straightReference;
    if (nodeCount<2 || (!data.elementScale.empty() && int(data.elementScale.size())!=elemCount))
        throw std::invalid_argument("请检查线缆节点数和原长分配。");
    for (auto x:{props.areaMm2,props.youngModulusMPa,props.densityKgM3,props.EA_N,
                 props.massPerLengthKgM,props.outerRadiusMm,props.shearModulusMPa})
        if (!(x>0.) || !std::isfinite(x)) throw std::invalid_argument("线缆截面和材料参数须为正。");
    for (auto x:{props.EIy_Nmm2,props.EIz_Nmm2,props.GJ_Nmm2,props.iyyMm4,props.izzMm4,props.jMm4})
        if (!std::isfinite(x) || x<0. || (!useAncf && x==0.))
            throw std::invalid_argument("请检查弯曲和扭转刚度。");
    if (useAncf && (props.kind==CableSectionKind::Rectangular ||
            std::abs(props.EIy_Nmm2-props.EIz_Nmm2)>1.e-10*std::max(props.EIy_Nmm2,props.EIz_Nmm2)))
        throw std::invalid_argument("索单元需要各向相同的抗弯刚度，不支持矩形截面。");
    if (!std::isfinite(rayleighAlpha) || !std::isfinite(rayleighBeta) || rayleighAlpha<0. || rayleighBeta<0.)
        throw std::invalid_argument("线缆阻尼系数须为非负数。");
    double chordSum=0.;
    for (int k=1;k<nodeCount;++k) {
        const double chord=(pts[k]-pts[k-1]).Length();
        if (!(chord>1.e-6) || !std::isfinite(chord)) throw std::invalid_argument("线缆相邻节点重合或坐标无效。");
        chordSum+=chord;
    }
    restLengthMm=data.restLengthMm==0. ? chordSum : data.restLengthMm;
    if (!(restLengthMm>0.) || !std::isfinite(restLengthMm)) throw std::invalid_argument("线缆原长无效。");
    std::vector<MotionVector<>> tangents;
    const auto rots=cableSectionFrames(pts,&tangents,data.frame);
    std::vector<MotionVector<>> x0Pos(nodeCount);
    x0Pos.front()=pts.front();
    double allocated=0.;
    for (int k=1;k<nodeCount;++k) {
        const auto span=pts[k]-pts[k-1];
        const double scale=data.elementScale.empty() ? restLengthMm/chordSum : data.elementScale[k-1];
        const double length=span.Length()*scale;
        if (!(length>1.e-6) || !std::isfinite(length)) throw std::invalid_argument("线缆单元原长无效。");
        x0Pos[k]=x0Pos[k-1]+(straightReference ? tangents.front()*length : span*scale);
        allocated+=length;
    }
    if (std::abs(allocated-restLengthMm)>1.e-9*restLengthMm)
        throw std::invalid_argument("线缆单元的原长之和与总原长不一致。");
    bindings=data.mounts;
    std::set<int> constrained;
    for (auto& mount:bindings) {
        if (!mount.body || mount.nodeIndex<0 || mount.nodeIndex>=nodeCount ||
            !constrained.insert(mount.nodeIndex).second)
            throw std::invalid_argument("夹具缺少安装体、节点无效或重复约束。");
        mount.localPoint=mount.body->TransformPointParentToLocal(pts[mount.nodeIndex]);
    }
    contact=data.contact;
    if (contact) {
        const auto& par=contact->params;
        if (contact->targets.empty() || !contact->nodes.empty() || !contact->loads.empty() ||
            !(par.radiusMm>0.) || !(par.stiffness_mN_mm>0.) || !(par.rampMm>0.) ||
            !(par.transitionMmS>0.) || !(par.mu>=0.) || !(par.damping_mNs_mm>=0.) ||
            !std::isfinite(par.radiusMm) || !std::isfinite(par.stiffness_mN_mm) || !std::isfinite(par.damping_mNs_mm) ||
            !std::isfinite(par.rampMm) || !std::isfinite(par.mu) || !std::isfinite(par.transitionMmS))
            throw std::invalid_argument("请检查线缆接触表面、半径、刚度与阻尼参数。");
        contact->validateSampling(pts);
        for (const auto& target:contact->targets)
            if (!target.body || !target.surface) throw std::invalid_argument("线缆接触面无效。");
        if (par.maxSpacingMm==0. && int(constrained.size())==nodeCount) throw std::invalid_argument("没有可参与接触的自由节点，请增加单元数。");
    }
    mesh = motion_types::make_shared<MotionMesh>();
    mesh->SetAutomaticGravity(true);
    if (!useAncf) {
        auto sec = motion_types::make_shared<MotionBeamSectionRayleighSimple>();
        sec->SetArea(props.areaMm2);
        sec->SetIyy(props.iyyMm4);
        sec->SetIzz(props.izzMm4);
        sec->SetJ(props.jMm4);
        sec->SetYoungModulus(props.youngModulusMPa * 1000.0);
        sec->SetGshearModulus(props.shearModulusMPa * 1000.0);
        sec->SetDensity(props.densityKgM3 * 1e-9);
        const double poisson = props.poisson;
        const double ks = 10.0 * (1.0 + poisson) / (12.0 + 11.0 * poisson);
        sec->SetKsy(ks);
        sec->SetKsz(ks);
        sec->SetBeamRaleyghDamping(rayleighBeta, rayleighAlpha);

        eulerNodes.reserve(nodeCount);
        for (int k = 0; k < nodeCount; ++k) {
            const motion::MotionFrame<> x0Frame(
                x0Pos[k],
                straightReference ? rots.front() : rots[k]);
            auto node = motion_types::make_shared<MotionNodeFEAxyzrot>(x0Frame);
            node->Frame() = motion::MotionFrame<>(pts[k], rots[k]);
            mesh->AddNode(node);
            eulerNodes.push_back(node);
        }

        eulerElems.reserve(elemCount);
        for (int e = 0; e < elemCount; ++e) {
            auto elem = motion_types::make_shared<MotionElementCableBeam>();
            elem->SetNodes(eulerNodes[e], eulerNodes[e + 1]);
            elem->SetSection(sec);
            elem->SetUseGeometricStiffness(true);
            if (!straightReference) {
                const motion::MotionVector<> dx = x0Pos[e + 1] - x0Pos[e];
                const motion::MotionVector<> yRef = (rots[e].Rotate(motion::MotionVector<>(0, 1, 0))
                                                   + rots[e + 1].Rotate(motion::MotionVector<>(0, 1, 0))).GetNormalized();
                motion::MotionMatrix33<> A0;
                A0.Set_A_Xdir(dx, yRef);
                const motion::MotionQuaternion<> qElem = A0.Get_A_quaternion();
                elem->SetNodeAreferenceRot(qElem.GetConjugate() % rots[e]);
                elem->SetNodeBreferenceRot(qElem.GetConjugate() % rots[e + 1]);
            }
            mesh->AddElement(elem);
            eulerElems.push_back(elem);
        }

        system.Add(mesh);

        for (auto& binding : bindings) {
            const auto k = binding.nodeIndex;
            const auto& body=binding.body;
            const bool lock=binding.clamped;
            auto link=std::make_shared<MotionLinkMateGeneric>(true,true,true,lock,lock,lock);
            link->Initialize(eulerNodes[k],body,MotionFrame<>(pts[k],rots[k]));
            system.AddLink(link);
            binding.mateLink=link;
        }
    } else {
        // 直线参考沿各跨分配自由长。预弯参考在积分点计量初始应变与曲率。
        auto sec = motion_types::make_shared<MotionBeamSectionCable>();
        sec->SetArea(props.areaMm2);
        sec->SetI(0.5 * (props.iyyMm4 + props.izzMm4));
        sec->SetYoungModulus(props.youngModulusMPa * 1000.0);
        sec->SetDensity(props.densityKgM3 * 1e-9);
        sec->SetBeamRaleyghDamping(0.0);

        const auto d0Dir = straightReference ? std::vector<motion::MotionVector<>>(nodeCount,tangents.front())
                                             : tangents;
        // 接触载荷建块时即需知道位置与梯度的有效自由度。只初始化本节点，
        // 其余网格与质量矩阵仍交由系统整体装配，避免提前触发其他机构的初始化。
        struct CableNode final : MotionNodeFEAxyzD {
            CableNode(MotionSystem& owner,const MotionVector<>& p,const MotionVector<>& d)
                : MotionNodeFEAxyzD(p,d) { SetupInitial(&owner); }
        };
        ancfNodes.reserve(nodeCount);
        for (int k = 0; k < nodeCount; ++k) {
            auto node = motion_types::make_shared<CableNode>(system,x0Pos[k], d0Dir[k]);
            mesh->AddNode(node);
            ancfNodes.push_back(node);
        }
        ancfElems.reserve(elemCount);
        for (int e = 0; e < elemCount; ++e) {
            auto elem = motion_types::make_shared<MotionElementCurvedCable>(x0Pos[e+1]-x0Pos[e],d0Dir[e],d0Dir[e+1],
                1000.0*props.EA_N,500.0*(props.EIy_Nmm2+props.EIz_Nmm2),rayleighAlpha,rayleighBeta);
            elem->SetNodes(ancfNodes[e], ancfNodes[e + 1]);
            elem->SetSection(sec);
            elem->SetAlphaDamp(0.0);
            mesh->AddElement(elem);
            ancfElems.push_back(elem);
        }
        system.Add(mesh);

        // 拉伸或压缩时斜率与位置保持相同的伸长比，避免端点单位斜率引起假应变。
        auto installedSlopes = tangents;
        for (auto& slope : installedSlopes)
            slope *= chordSum/restLengthMm;
        // 索原长由 X0 决定。先保留预弯参考态，再更新安装位置与斜率并连接刚体。
        for (int k=0;k<nodeCount;++k) {
            ancfNodes[k]->SetPos(pts[k]);
            ancfNodes[k]->SetD(installedSlopes[k]);
        }
        for (auto& binding : bindings) {
            const auto& node = ancfNodes[binding.nodeIndex];
            binding.pointLink = std::make_shared<MotionLinkPointFrame>();
            binding.pointLink->Initialize(node, binding.body);
            system.AddLink(binding.pointLink);
            if (binding.clamped) {
                binding.directionLink = std::make_shared<MotionLinkDirFrame>();
                binding.directionLink->Initialize(node, binding.body);
                system.AddLink(binding.directionLink);
            }
        }
    }

    if (contact) {
        for (int k=0;k<nodeCount;++k) {
            if (contact->params.maxSpacingMm==0. && constrained.count(k)) continue;
            if (useAncf) contact->nodes.push_back(ancfNodes[k]);
            else contact->nodes.push_back(eulerNodes[k]);
        }
        auto container=std::make_shared<MotionLoadContainer>();
        contact->attach(*container,pts);
        system.Add(container);
    }
}

inline CableBend MotionCableLine::centerline(CableLineState& state,std::vector<CableArcSample>* arcs) const {
    auto& nodePts=state.positionsMm;
    nodePts.clear();
    state.rotations.clear();
    std::vector<MotionVector<>> slopes;
    std::vector<double> lengths;
    const auto n=useAncf ? ancfNodes.size() : eulerNodes.size();
    nodePts.reserve(n);
    slopes.reserve(n);
    if (useAncf) {
        for (const auto& node:ancfNodes) {
            nodePts.push_back(node->GetPos());
            slopes.push_back(node->GetD());
        }
        for (const auto& element:ancfElems) lengths.push_back(element->GetRestLength());
    } else {
        state.rotations.reserve(n);
        for (const auto& node:eulerNodes) {
            nodePts.push_back(node->Frame().GetPos());
            state.rotations.push_back(node->Frame().GetRot());
            slopes.push_back(state.rotations.back().Rotate(MotionVector<>(1.,0.,0.)));
        }
    }
    const auto bend=measureCableBend(nodePts,slopes,lengths,arcs);
    if (nodePts.size()<2 || (arcs && arcs->size()+1!=n) || !(bend.lengthMm>0.) ||
            !std::isfinite(bend.maxCurvature) || !std::isfinite(bend.lengthMm))
        throw std::runtime_error("线缆中心线退化，请检查参数或减小步长。");
    return bend;
}

namespace CableLineDetail {
inline std::array<double, 3> extractMateForceWorldN(const std::shared_ptr<motion::MotionLinkMateGeneric>& link)
{
    if (!link || !link->GetBody2())
        return {0.0, 0.0, 0.0};
    const motion::MotionMatrix33<> A = link->GetBody2()->GetA() * link->GetFrame2().GetA();
    const motion::MotionVector<> fWorld = A * link->Get_react_force();
    return {fWorld.x() * 0.001, fWorld.y() * 0.001, fWorld.z() * 0.001};
}

inline std::array<double, 3> extractMateTorqueWorldNmm(const std::shared_ptr<motion::MotionLinkMateGeneric>& link)
{
    if (!link || !link->GetBody2())
        return {0.0, 0.0, 0.0};
    const motion::MotionMatrix33<> A = link->GetBody2()->GetA() * link->GetFrame2().GetA();
    const motion::MotionVector<> tWorld = A * link->Get_react_torque();
    return {tWorld.x() * 0.001, tWorld.y() * 0.001, tWorld.z() * 0.001};
}
} // namespace CableLineDetail

inline CableLineOutput MotionCableLine::Sample(double timeS,CableLineState* state) const {
    using namespace CableLineDetail;
    CableLineState scratch;
    auto& current=state ? *state : scratch;
    CableLineOutput rec;
    rec.timeS=timeS;
    if (contact) rec.contact=contact->sample();
    std::vector<CableArcSample> arcs;
    const auto bend=centerline(current,&arcs);
    rec.lengthMm=bend.lengthMm;
    rec.maxCurvaturePerMm=bend.maxCurvature;
    rec.criticalAbscissaMm=bend.stationMm;
    rec.criticalPointMm={bend.point.x(),bend.point.y(),bend.point.z()};
    rec.nodePositionsMm.reserve(current.positionsMm.size());
    for (const auto& p:current.positionsMm) rec.nodePositionsMm.push_back({p.x(),p.y(),p.z()});
    rec.segments.resize(arcs.size());
    rec.minTensionN=std::numeric_limits<double>::infinity();
    rec.maxTensionN=-std::numeric_limits<double>::infinity();
    rec.hasStress=props.kind!=CableSectionKind::DirectRigidity;
    rec.hasTorsion=!useAncf;
    const int nElems=int(arcs.size());
    auto& nodeStress=current.nodeStressMPa;
    nodeStress.assign(current.positionsMm.size(),0.);
    const auto& p=props;
    const bool rectangular=p.kind==CableSectionKind::Rectangular;
    const double wb=p.iyyMm4/p.outerRadiusMm;
    const double wt=rectangular ? CableSectionDetail::rectangularTorsion(p.widthYMm,p.thicknessZMm).wt :
                                  p.jMm4/p.outerRadiusMm;

    // 梁单元弯矩沿轴线线性变化，必须检查两端。索单元还检查内部截面。
    // 共享节点取两侧较大值，保留夹具处的峰值。直接输入刚度无法确定实际截面应力。
    for (int e=0; e<nElems; ++e) {
        auto& segment=rec.segments[e];
        const auto& arc=arcs[e];
        segment.startMm=arc.firstMm;
        segment.endMm=arc.lastMm;
        segment.bendStationMm=arc.peakMm;
        segment.bendPointMm={arc.pointMm.x(),arc.pointMm.y(),arc.pointMm.z()};
        segment.curvaturePerMm=arc.curvaturePerMm;
        const int intervals = useAncf ? 8 : 1;
        for (int i=0; i<=intervals; ++i) {
            const double eta = 2.*i/intervals - 1.;
            double axial=0., bending=0., torsion=0., normalBend=0.;
            if (useAncf) {
                auto& cable=*ancfElems[e];
                cable.elasticSection(eta,axial,bending);
                if (rec.hasStress) normalBend = bending/wb;
            } else {
                motion::MotionVector<> f,m;
                eulerElems[e]->EvaluateSectionForceTorque(eta,f,m);
                axial = .001*f.x();
                if (rec.hasStress) {
                    // EvaluateSectionForceTorque 使用 mN 与 mN·mm，输出共旋局部弹性内力。
                    const auto end=static_cast<std::size_t>(i);
                    segment.axialStrain[end] = axial/p.EA_N;
                    segment.bendYPerMm[end] = .001*m.y()/p.EIy_Nmm2;
                    segment.bendZPerMm[end] = .001*m.z()/p.EIz_Nmm2;
                    if (!std::isfinite(segment.axialStrain[end]) || !std::isfinite(segment.bendYPerMm[end]) ||
                        !std::isfinite(segment.bendZPerMm[end]))
                        throw std::runtime_error("线缆截面弹性应变异常，请检查材料与截面刚度。");
                }
                bending = .001*std::hypot(m.y(),m.z());
                torsion = .001*std::abs(m.x());
                if (rec.hasStress)
                    normalBend = rectangular
                        ? .0005*(std::abs(m.y())*p.thicknessZMm/p.iyyMm4 + std::abs(m.z())*p.widthYMm/p.izzMm4)
                        : bending/wb;
            }
            if (!std::isfinite(axial) || !std::isfinite(bending) || !std::isfinite(torsion))
                throw std::runtime_error("第 "+std::to_string(e+1)+" 个线缆单元内力异常，请检查参数或减小步长。");
            segment.minAxialN = i ? std::min(segment.minAxialN,axial) : axial;
            segment.maxAxialN = i ? std::max(segment.maxAxialN,axial) : axial;
            segment.bendingNmm = std::max(segment.bendingNmm,bending);
            segment.torsionNmm = std::max(segment.torsionNmm,torsion);
            if (e==0 && i==0) rec.endTensionIN=axial;
            if (e==nElems-1 && i==intervals) rec.endTensionJN=axial;
            rec.maxTensionN = std::max(rec.maxTensionN,axial);
            rec.minTensionN = std::min(rec.minTensionN,axial);
            rec.maxBendingMomentNmm = std::max(rec.maxBendingMomentNmm,bending);
            rec.maxTorsionalMomentNmm = std::max(rec.maxTorsionalMomentNmm,torsion);
            if (!rec.hasStress) continue;

            // 轴向正应力、双向弯曲外缘正应力和扭转剪应力分别取包络。
            const double sigma = std::abs(axial)/p.areaMm2 + normalBend;
            const double tau = torsion/wt;
            const double vm = std::sqrt(sigma*sigma + 3.*tau*tau);
            rec.maxEquivalentStressMPa = std::max(rec.maxEquivalentStressMPa,vm);
            segment.stressMPa = std::max(segment.stressMPa,vm);
            if (i*2<=intervals) nodeStress[e]=std::max(nodeStress[e],vm);
            if (i*2>=intervals) nodeStress[e+1]=std::max(nodeStress[e+1],vm);
        }
    }

    rec.mountPointsMm.reserve(bindings.size());
    for (const auto& binding : bindings) {
        // 使用实际夹持体的连接点。接口体可相对整件变形，不能按整件的初始质心反推。
        const auto mount=binding.body->TransformPointLocalToParent(binding.localPoint);
        rec.mountPointsMm.push_back({mount.x(),mount.y(),mount.z()});
        std::array<double, 3> force{}, torque{};
        if (useAncf) {
            const auto& point = binding.pointLink;
            const auto& direction = binding.directionLink;
            if (point) {
                const auto f = point->GetLinkAbsoluteCoords().rot.Rotate(point->GetReactionOnBody());
                force = {0.001*f.x(), 0.001*f.y(), 0.001*f.z()};
            }
            if (direction) {
                const auto m = direction->GetLinkAbsoluteCoords().rot.Rotate(direction->GetReactionOnBody());
                torque = {0.001*m.x(), 0.001*m.y(), 0.001*m.z()};
            }
        } else {
            force = extractMateForceWorldN(binding.mateLink);
            torque = extractMateTorqueWorldNmm(binding.mateLink);
        }
        if (binding.waypoint >= 0) {
            rec.waypointForcesN.push_back(force);
            rec.waypointTorquesNmm.push_back(torque);
        } else if (binding.nodeIndex == 0) {
            rec.clampForceIN = force;
            rec.clampTorqueINmm = torque;
        } else {
            rec.clampForceJN = force;
            rec.clampTorqueJNmm = torque;
        }
    }
    return rec;
}

// 系统输出插槽只读取当前状态，不缓存试探步。分段矩阵由 Sample() 在接受时刻生成。
inline void registerCableOutput(MotionSystem& system,const std::shared_ptr<MotionCableLine>& line,
                                const std::string& id) {
    if (!line || id.empty()) throw std::invalid_argument("缺少线缆或输出标识。");
    system.RegisterOutputChannel("Cable."+id+".PeakCurvature","1/mm",
        [line](const MotionSystem&,double){return line->Bend().maxCurvature;},"线缆中心线最大曲率");
}

} // namespace fea
} // namespace motion
