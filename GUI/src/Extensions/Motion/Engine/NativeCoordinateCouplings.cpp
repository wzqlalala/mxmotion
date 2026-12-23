#include "NativeCoordinateCouplings.h"
#include "NativeMotionRuntime.h"
#include <motion/physics/Body.h>
#include <motion/physics/Link.h>
#include <motion/solver/ConstraintNgeneric.h>
#include <motion/solver/SystemDescriptor.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <stdexcept>

namespace MotionOcc {
namespace {
using namespace motion;
using V=MotionVector<>;
using Array=MotionVectorDynamic<>;
constexpr double turn=6.2831853071795864769;

V components(const QJsonValue& data)
{
    const auto p=data.toObject();
    return {p["x"].toDouble(),p["y"].toDouble(),p["z"].toDouble()};
}

struct Term {
    int action=0,base=0;
    bool rotary=false;
    V offsetI,offsetJ,xI,xJ,yJ,zJ;
    double weight=0.,initial=0.,coordinate=0.,rate=0.;
};

// 单个理想传动方程。一个自由度的系数可以为正或负。所有反力来自同一个乘子。
// 以运动副的安装姿态为零位，位移按 mm，转角按 rad，转速通过相对角速度直接获得。
class CoordinateRelation final:public MotionLink {
public:
    explicit CoordinateRelation(NativeMotionSystem& system,const NativeMotionDocument& doc,const QJsonObject& row)
        : id(row["id"].toInt(-1))
    {
        const auto definitions=row["terms"].toArray();
        if (definitions.size()!=2 && definitions.size()!=3)
            throw std::invalid_argument("行程关联应有两个或三个运动副。");
        auto lookup=[&](int key) {
            const auto p=system.SearchBody(key<0?"ground":std::to_string(key).c_str());
            if (!p) throw std::invalid_argument("找不到传动侧的运动体，请检查装配。");
            auto found=std::find(bodies.begin(),bodies.end(),p.get());
            if (found!=bodies.end()) return int(found-bodies.begin());
            bodies.push_back(p.get());
            return int(bodies.size()-1);
        };
        double scale=0;
        for (const auto& value:definitions) {
            const auto v=value.toObject();
            const int jointId=v["jointId"].toInt(-1);
            const auto joint=doc.entity("joints",jointId);
            if (joint.isEmpty() || !joint["enabled"].toBool(true))
                throw std::invalid_argument("行程关联缺少启用的运动副。");
            Term term;
            term.action=lookup(joint["actionBodyId"].toInt(-1));
            term.base=lookup(joint["baseBodyId"].toInt(-1));
            term.rotary=v["coordinate"]=="Rotation";
            auto& a=*bodies[term.action];
            auto& b=*bodies[term.base];
            const auto z0=components(joint["axis"]);
            if (!(z0.Length()>1e-12) || term.action==term.base)
                throw std::invalid_argument("行程关联的轴向或附着体无效。");
            const auto z=z0*(1./z0.Length());
            const auto perp=Vcross(std::abs(z.z())>.8?VECT_X:VECT_Z,z);
            const auto x=perp*(1./perp.Length());
            const auto origin=components(joint["origin"]);
            term.offsetI=a.GetRot().RotateBack(origin-a.GetPos());
            term.offsetJ=b.GetRot().RotateBack(origin-b.GetPos());
            term.xI=a.GetRot().RotateBack(x);
            term.xJ=b.GetRot().RotateBack(x);
            term.yJ=b.GetRot().RotateBack(Vcross(z,x));
            term.zJ=b.GetRot().RotateBack(z);
            term.weight=v["weight"].toDouble();
            term.initial=term.coordinate=v["initial"].toDouble();
            if (!std::isfinite(term.weight) || term.weight==0)
                throw std::invalid_argument("传动系数必须为有限的非零数。");
            scale=std::max(scale,std::abs(term.weight));
            terms.push_back(term);
        }
        // 方程整体缩放不改变行程、广义力或功率。
        for (auto& term:terms) {
            term.weight/=scale;
            if (std::abs(term.weight)<1.e-12)
                throw std::invalid_argument("传动系数相差过大，请核对长度和角度单位。");
        }
        Body1=bodies[terms.front().action];
        Body2=bodies[terms.front().base];
        bind();
        Update(0.,false);
    }

    CoordinateRelation(const CoordinateRelation& other):MotionLink(other),id(other.id),terms(other.terms),
        bodies(other.bodies),lambda(other.lambda)
    {
        bind();
        Update(other.MotionTime,false);
        equation.Set_l_i(lambda);
    }
    CoordinateRelation* Clone() const override {return new CoordinateRelation(*this);}
    int GetDOF() override {return 0;}
    int GetDOF_w() override {return 0;}
    int GetDOC() override {return 1;}
    int GetDOC_c() override {return 1;}
    int GetDOC_d() override {return 0;}
    int GetNumCoords() override {return int(6*bodies.size());}
    Array GetConstraintViolation() const override {Array out(1);out(0)=position;return out;}
    void Setup() override {Update(MotionTime,false);}
    void SetDisabled(bool disabled) override {MotionLink::SetDisabled(disabled);enable();}
    void SetBroken(bool broken) override {MotionLink::SetBroken(broken);enable();}
    using MotionLink::Update;
    void Update(double time,bool assets=true) override
    {
        MotionTime=time;
        enable();
        position=velocity=bias=0.;
        jacobian.setZero();
        if (IsActive()) {
            for (auto& t:terms) {
                if (t.rotary) angular(t); else linear(t);
                position+=t.weight*t.coordinate;
                velocity+=t.weight*t.rate;
            }
            if (!std::isfinite(position) || !std::isfinite(velocity) || !std::isfinite(bias) || !jacobian.allFinite())
                throw std::runtime_error("传动行程或速度无效，请核对装配和传动系数。");
            double effective=0;
            for (int i=0;i<int(bodies.size());++i) {
                if (bodies[i]->Variables().IsActive()) effective+=jacobian.middleCols(6*i,6).squaredNorm();
            }
            if (!(effective>1.e-26)) throw std::runtime_error("传动各项相互抵消或全部固定，无法建立独立行程约束。");
            ConstraintsLoadJacobians();
        }
        MotionPhysicsItem::Update(time,assets);
    }
    void IntStateGatherReactions(unsigned off,Array& values) override {values(off)=IsActive()?lambda:0.;}
    void IntStateScatterReactions(unsigned off,const Array& values) override {lambda=IsActive()?values(off):0.;}
    void IntLoadResidual_CqL(unsigned off,Array& residual,const Array& forces,double c) override
    {
        if (IsActive()) equation.MultiplyTandAdd(residual,c*forces(off));
    }
    void IntLoadConstraint_C(unsigned off,Array& residual,double c,bool clamp,double limit) override
    {
        if (IsActive()) residual(off)+=bounded(c*position,clamp,limit);
    }
    void IntLoadConstraint_Ct(unsigned,Array&,double) override {}
    void IntToDescriptor(unsigned,const MotionStateDelta&,const Array&,unsigned off,const Array& l,const Array& rhs) override
    {
        if (!IsActive()) return;
        equation.Set_l_i(l(off));equation.Set_b_i(rhs(off));
    }
    void IntFromDescriptor(unsigned,MotionStateDelta&,unsigned off,Array& values) override
    {
        if (IsActive()) values(off)=equation.Get_l_i();
    }
    void InjectConstraints(MotionSystemDescriptor& sys) override
    {
        if (IsActive()) {Update(MotionTime,false);sys.InsertConstraint(&equation);}
    }
    void ConstraintsBiReset() override {equation.Set_b_i(0.);}
    void ConstraintsBiLoad_C(double factor,double limit,bool clamp) override
    {
        if (IsActive()) equation.Set_b_i(equation.Get_b_i()+bounded(factor*position,clamp,limit));
    }
    void ConstraintsBiLoad_Ct(double) override {}
    void ConstraintsBiLoad_Qc(double factor) override
    {
        if (IsActive()) equation.Set_b_i(equation.Get_b_i()-factor*bias);
    }
    void ConstraintsLoadJacobians() override
    {
        if (!IsActive()) return;
        for (int i=0;i<int(bodies.size());++i) equation.Get_Cq_N(i)=jacobian.middleCols(6*i,6);
    }
    void ConstraintsFetch_react(double scale) override {lambda=IsActive()?scale*equation.Get_l_i():0.;}

    const int id;
    std::vector<Term> terms;
    double effort(const Term& t) const {return lambda*t.weight*.001;}
    double error() const {return position;}

private:
    void enable()
    {
        equation.SetDisabled(!IsActive());
        if (!IsActive()) lambda=0.;
    }
    void bind()
    {
        std::vector<MotionVariables*> blocks;
        for (auto* body:bodies) blocks.push_back(&body->Variables());
        equation.SetMode(CONSTRAINT_LOCK);
        equation.SetVariables(std::move(blocks));
        jacobian.setZero(1,GetNumCoords());
        enable();
    }
    static double bounded(double v,bool clamp,double limit)
    {
        return clamp?std::clamp(v,-std::abs(limit),std::abs(limit)):v;
    }
    // 各副可以共用运动体，必须先累加同一刚体的所有项再装配一行约束。
    void accumulate(int index,const V& linearPart,const V& angularPart,double weight)
    {
        const auto local=bodies[index]->GetRot().RotateBack(angularPart);
        for (int j=0;j<3;++j) {
            jacobian(0,6*index+j)+=weight*linearPart[j];
            jacobian(0,6*index+j+3)+=weight*local[j];
        }
    }
    void linear(Term& t)
    {
        auto& a=*bodies[t.action];auto& b=*bodies[t.base];
        const auto ra=a.GetRot().Rotate(t.offsetI),rb=b.GetRot().Rotate(t.offsetJ);
        const auto axis=b.GetRot().Rotate(t.zJ);
        const auto separation=(a.GetPos()+ra)-(b.GetPos()+rb);
        const auto wa=a.GetWvel_par(),wb=b.GetWvel_par();
        const auto armRateA=Vcross(wa,ra),armRateB=Vcross(wb,rb);
        const auto relative=a.GetPos_dt()+armRateA-b.GetPos_dt()-armRateB;
        const auto axisRate=Vcross(wb,axis);
        t.coordinate=t.initial+axis.Dot(separation);
        t.rate=axis.Dot(relative)+axisRate.Dot(separation);
        bias+=t.weight*(axis.Dot(Vcross(wa,armRateA)-Vcross(wb,armRateB))+
            2.*axisRate.Dot(relative)+Vcross(wb,axisRate).Dot(separation));
        accumulate(t.action,axis,Vcross(ra,axis),t.weight);
        accumulate(t.base,-axis,Vcross(axis,separation+rb),t.weight);
    }
    void angular(Term& t)
    {
        auto& a=*bodies[t.action];auto& b=*bodies[t.base];
        const auto x=a.GetRot().Rotate(t.xI),u=b.GetRot().Rotate(t.xJ),v=b.GetRot().Rotate(t.yJ);
        const auto wa=a.GetWvel_par(),wb=b.GetWvel_par();
        const double c=u.Dot(x),s=v.Dot(x),d=c*c+s*s;
        if (d<1.e-12) throw std::runtime_error("行程关联的转轴接近奇异姿态，请减小步长或核对轴线。");
        // 相对于当前迭代点展开。回退到上一步时仍按最近分支反向展开。
        t.coordinate+=std::remainder(t.initial+std::atan2(s,c)-t.coordinate,turn);
        const auto direction=v*c-u*s;
        const auto gradient=Vcross(x,direction)*(1./d);
        const auto wx=Vcross(wa,x),wu=Vcross(wb,u),wv=Vcross(wb,v);
        const double dc=wu.Dot(x)+u.Dot(wx),ds=wv.Dot(x)+v.Dot(wx);
        const auto deriv=(Vcross(wx,direction)+Vcross(x,wv*c+v*dc-wu*s-u*ds)-
                          gradient*(2.*(c*dc+s*ds)))*(1./d);
        t.rate=gradient.Dot(wa-wb);
        bias+=t.weight*deriv.Dot(wa-wb);
        accumulate(t.action,VNULL,gradient,t.weight);
        accumulate(t.base,VNULL,gradient,-t.weight);
    }

    std::vector<MotionBody*> bodies;
    MotionConstraintNgeneric equation;
    MotionMatrixDynamic<> jacobian;
    double position=0.,velocity=0.,bias=0.,lambda=0.;
};
} // namespace

void installCoordinateCouplings(NativeMotionSystem& system,const NativeMotionDocument& doc)
{
    for (const auto& item:doc.collection("coordinateCouplings")) {
        const auto row=item.toObject();
        if (!row["enabled"].toBool(true)) continue;
        auto link=motion_types::make_shared<CoordinateRelation>(system,doc,row);
        link->SetNameString("COORD_REL_"+std::to_string(link->id));
        system.AddLink(link);
    }
}

void registerCoordinateCouplings(NativeMotionSystem& system,const NativeMotionDocument& doc,
    std::vector<ResultChannel>& channels,
    std::vector<std::function<void(std::vector<ResultChannel>&)>>& readers)
{
    if (doc.collection("coordinateCouplings").isEmpty()) return;
    for (const auto& base:system.Get_linklist()) {
        const auto link=std::dynamic_pointer_cast<CoordinateRelation>(base);
        if (!link) continue;
        const auto start=channels.size();
        int n=0;
        for (const auto& t:link->terms) {
            const auto suffix=QString::number(++n);
            channels.push_back({"coordinateCouplings",link->id,"Travel"+suffix,t.rotary?"rad":"mm",1,{}});
            channels.push_back({"coordinateCouplings",link->id,"Rate"+suffix,t.rotary?"rad/s":"mm/s",1,{}});
            channels.push_back({"coordinateCouplings",link->id,"Effort"+suffix,t.rotary?"N·mm":"N",1,{}});
            channels.push_back({"coordinateCouplings",link->id,"Power"+suffix,"W",1,{}});
        }
        channels.push_back({"coordinateCouplings",link->id,"PowerSum","W",1,{}});
        readers.push_back([link,start](std::vector<ResultChannel>& results) {
            auto at=start;
            double power=0.;
            for (const auto& t:link->terms) {
                const double effort=link->effort(t),work=effort*t.rate*.001;
                results[at++].values.push_back(t.coordinate);
                results[at++].values.push_back(t.rate);
                results[at++].values.push_back(effort);
                results[at++].values.push_back(work);
                power+=work;
            }
            results[at].values.push_back(power);
        });
    }
}
} // namespace MotionOcc
