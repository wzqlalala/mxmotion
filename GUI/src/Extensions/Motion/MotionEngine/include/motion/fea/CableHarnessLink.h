#pragma once

#include "motion/fea/CableLine.h"

namespace motion {
namespace fea {

// Slide 约束指定材料节点在随体无限直线上，允许自由转动，不描述跨单元穿环。
enum class CableGuideMode { Pivot, Slide, Clamp };

struct CableHarnessLinkState {
    MotionVector<> pointMm, originMm, axisWorld;
    // 世界系，线缆施于支承（分支时为主线）的力、关于支承标架原点的力矩。
    MotionVector<> forceN, torqueNmm;
    double slideMm, slideSpeedMmS;
    double supportPowerW, cablePowerW, positionErrorMm;
};

class CableHarnessLink {
    using Node = MotionNodeFEAxyzrot;
    using Line = std::shared_ptr<MotionCableLine>;
    std::shared_ptr<Node> node;
    std::shared_ptr<MotionBodyFrame> support;
    std::shared_ptr<MotionLinkMateGeneric> mate;
    CableGuideMode mode;
    CableHarnessLink() = default;

    static std::shared_ptr<Node> freeNode(MotionSystem& sys, const Line& line, int index, bool trunk) {
        if (!line || line->IsAncf() || line->Mesh()->GetSystem()!=&sys ||
            index<0 || unsigned(index)>=line->Mesh()->GetNnodes())
            throw std::invalid_argument("需指定当前系统内有效的共旋线缆节点。");
        auto n=std::dynamic_pointer_cast<Node>(line->Mesh()->GetNode(index));
        if (!n || n->IsFixed()) throw std::invalid_argument("连接节点已固定或类型错误。");
        for (const auto& item:sys.Get_linklist()) {
            auto link=std::dynamic_pointer_cast<MotionLinkMateGeneric>(item);
            // 主线可承接多条独立支线，已作为支线端或夹持点的节点不可重复约束。
            if (link && (link->GetBody1()==n.get() || (!trunk && link->GetBody2()==n.get())))
                throw std::invalid_argument("该节点已连接或已夹持。");
        }
        return n;
    }

    static std::shared_ptr<CableHarnessLink> attach(MotionSystem& sys, std::shared_ptr<Node> n,
        std::shared_ptr<MotionBodyFrame> body, const MotionFrame<>& local, CableGuideMode kind) {
        bool lock=kind==CableGuideMode::Clamp;
        bool slide=kind==CableGuideMode::Slide;
        if ((!slide && !lock && kind!=CableGuideMode::Pivot) ||
            !(std::abs(local.GetRot().Length()-1.)<1.e-10))
            throw std::invalid_argument("导向模式或安装姿态无效。");
        const MotionFrame<> world=local >> *body;
        const auto gap=world.GetRot().RotateBack(n->GetPos()-world.GetPos());
        if (!std::isfinite(gap.Length()) || !(MotionVector<>(gap.x(),gap.y(),slide?0.:gap.z()).Length()<1.e-7))
            throw std::invalid_argument("安装点不重合或节点偏离导向轴。");
        auto result=std::shared_ptr<CableHarnessLink>(new CableHarnessLink);
        result->node=n;
        result->support=body;
        result->mode=kind;
        result->mate=std::make_shared<MotionLinkMateGeneric>(true,true,!slide,lock,lock,lock);
        // 初装时两标架方向一致，固接保留分支本身的初始夹角。
        MotionFrame<> frameI(VNULL,n->GetRot().GetConjugate()*world.GetRot());
        result->mate->Initialize(n,body,true,frameI,local);
        sys.AddLink(result->mate);
        return result;
    }

  public:
    static std::shared_ptr<CableHarnessLink> Branch(MotionSystem& sys,const Line& branch,int endIndex,
        const Line& main,int mainIndex,bool welded=false) {
        auto end=freeNode(sys,branch,endIndex,false);
        if (branch==main || (endIndex!=0 && unsigned(endIndex+1)!=branch->Mesh()->GetNnodes()))
            throw std::invalid_argument("支线须以端点连接另一根主线。");
        return attach(sys,end,freeNode(sys,main,mainIndex,true),MotionFrame<>(),
                      welded?CableGuideMode::Clamp:CableGuideMode::Pivot);
    }

    static std::shared_ptr<CableHarnessLink> Guide(MotionSystem& sys,const Line& line,int index,
        const std::shared_ptr<MotionBody>& body,const MotionFrame<>& localGuideMm,CableGuideMode mode) {
        if (!body || body->GetSystem()!=&sys) throw std::invalid_argument("导向支承须在当前系统内。");
        return attach(sys,freeNode(sys,line,index,false),body,localGuideMm,mode);
    }

    bool Sliding() const {return mode==CableGuideMode::Slide;}
    CableHarnessLinkState Sample() const {
        CableHarnessLinkState s;
        const auto& local=mate->GetFrame2();
        const MotionFrame<> world=local >> *support;
        s.pointMm=node->GetPos();
        s.originMm=world.GetPos();
        s.axisWorld=world.GetRot().Rotate(VECT_Z);
        const auto r=s.pointMm-s.originMm;
        const auto v=support->PointSpeedLocalToParent(local.GetPos());
        const auto omega=support->GetWvel_par();
        s.slideMm=mode==CableGuideMode::Slide ? Vdot(r,s.axisWorld) : 0.;
        s.slideSpeedMmS=mode==CableGuideMode::Slide ?
            Vdot(node->GetPos_dt()-v-Vcross(omega,r),s.axisWorld) : 0.;
        s.positionErrorMm=(r-s.axisWorld*s.slideMm).Length();
        s.forceN=world.GetRot().Rotate(mate->Get_react_force())*.001;
        const auto couple=world.GetRot().Rotate(mate->Get_react_torque())*.001;
        s.torqueNmm=couple+Vcross(r,s.forceN);
        s.supportPowerW=.001*(Vdot(v,s.forceN)+Vdot(omega,s.torqueNmm));
        s.cablePowerW=-.001*(Vdot(node->GetPos_dt(),s.forceN)+Vdot(node->GetWvel_par(),couple));
        return s;
    }
};

// 与单线使用相同的系统输出总线。传入稳定标识，例如 2.Guide.1。
inline void registerCableHarnessOutput(MotionSystem& sys,const std::shared_ptr<CableHarnessLink>& link,
                                       const std::string& id) {
    if (!link || id.empty()) throw std::invalid_argument("缺少线束连接或输出标识。");
    const auto key="Cable."+id+".";
    sys.RegisterOutputChannel(key+"force_N","N",
        [link](const MotionSystem&,double){return link->Sample().forceN.Length();},"线缆作用于支承或主线的合力");
    sys.RegisterOutputChannel(key+"power_W","W",
        [link](const MotionSystem&,double){return link->Sample().supportPowerW;},"支承或主线获得的功率");
    if (link->Sliding()) sys.RegisterOutputChannel(key+"travel_mm","mm",
        [link](const MotionSystem&,double){return link->Sample().slideMm;},"材料节点相对随体导向原点的有符号滑程");
}

} // namespace fea
} // namespace motion
