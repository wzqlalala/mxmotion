#include "motion/physics/FlexibleContact.h"
#include "motion/physics/FlexibleContactSurface.h"
#include "motion/physics/Body.h"
#include "motion/physics/ImpactNormalLaw.h"
#include "motion/physics/Loadable.h"
#include "motion/physics/System.h"
#include "motion/physics/SystemExtensions.h"
#include "motion/solver/KblockGeneric.h"

#include <set>

namespace motion {
namespace flex_contact {

using detail::Vec;
using detail::Weights;
using detail::Tri;
using Mat = Eigen::Matrix3d;
using Rows = Eigen::Matrix<double,3,Eigen::Dynamic>;
using Vector = Eigen::VectorXd;

namespace {

Mat crossMatrix(const Vec& v) {
    Mat a;
    a << 0.,-v.z(),v.y(), v.z(),0.,-v.x(), -v.y(),v.x(),0.;
    return a;
}

// 实体三角化常把相邻曲面的公共边重复输出。只在刚体上按位置合并，柔性节点由网格编号决定。
void weldRigid(std::vector<Vec>& positions, std::vector<Tri>& faces) {
    if (positions.empty()) return;
    detail::Box box;
    for (const auto& x:positions) {
        if (!x.allFinite()) throw std::invalid_argument("刚体接触表面的坐标无效。");
        box.fit(x);
    }
    const double tol=std::max(1.,(box.hi-box.lo).norm())*1e-9;
    std::map<std::array<long long,3>,std::vector<int>> buckets;
    std::vector<Vec> unique;
    std::vector<int> rows;
    for (const auto& v:positions) {
        const Vec scaled=(v-box.lo)/tol;
        const long long a=std::llround(scaled.x()), b=std::llround(scaled.y()), c=std::llround(scaled.z());
        int index=-1;
        for (int i=-1;i<=1 && index<0;++i)
            for (int j=-1;j<=1 && index<0;++j)
                for (int k=-1;k<=1 && index<0;++k) {
                    auto it=buckets.find({{a+i,b+j,c+k}});
                    if (it!=buckets.end()) for (int row:it->second)
                        if ((unique[row]-v).squaredNorm()<=tol*tol) { index=row; break; }
                }
        if (index<0) {
            index=int(unique.size());
            unique.push_back(v);
            buckets[{{a,b,c}}].push_back(index);
        }
        rows.push_back(index);
    }
    for (auto& t:faces) for (int& i:t) {
        if (i<0 || i>=int(rows.size())) throw std::invalid_argument("刚体接触面索引越界。");
        i=rows[i];
    }
    positions.swap(unique);
}

} // namespace

// 一个刚性参考标架和可选的模态坐标。仅共用单表面的树，接触对的材料和载荷互相独立。
class Surface {
  public:
    std::shared_ptr<MotionBody> body;
    Modes modes;
    detail::Tree tree;
    std::vector<Vec> reference;
    Eigen::MatrixXd phi;
    Vector lastQ;

    Surface(const std::shared_ptr<MotionBody>& frame,const Mesh& mesh,const Modes& binding)
        :body(frame),modes(binding) {
        if (!body) throw std::invalid_argument("缺少接触参考体。");
        const int m=modes.variables?modes.variables->Get_ndof():0;
        if (m!=mesh.shapes.cols() || (modes.variables && (m<1 || !modes.offset || !modes.q || !modes.qdot ||
            mesh.shapes.rows()!=3*int(mesh.points_mm.size()) || !mesh.shapes.allFinite())))
            throw std::invalid_argument("外表面节点与平动振型、模态自由度不匹配。");
        tree.faces=mesh.faces;
        const Mat back=body->GetA().transpose();
        for (const Vec& v:mesh.points_mm) tree.x.push_back(back*(v-body->GetPos().eigen()));
        if (!m) weldRigid(tree.x,tree.faces);
        tree.build();
        reference=tree.x;
        if (m) {
            phi.resize(mesh.shapes.rows(),m);
            phi.setZero();
            for (int i:tree.vertices)
                phi.middleRows<3>(3*i).noalias()=back*mesh.shapes.middleRows<3>(3*i);
            if (phi.squaredNorm()==0.) throw std::invalid_argument("接触外表面没有有效平动振型，请检查附着区和保留模态。");
        }
    }

    void deform(const Vector& q) {
        if (!q.size() || (q.size()==lastQ.size() && (q.array()==lastQ.array()).all())) return;
        for (int i:tree.vertices) {
            tree.x[i]=reference[i]+phi.middleRows<3>(3*i)*q;
            if (!tree.x[i].allFinite()) throw std::domain_error("接触变形含非有限值。");
        }
        tree.refit();
        lastQ=q;
    }
};

SurfacePtr makeSurface(const std::shared_ptr<MotionBody>& frame,const Mesh& initial,const Modes& modes) {
    return std::make_shared<Surface>(frame,initial,modes);
}

namespace {

struct Variables {
    struct Block {
        MotionVariables* var;
        std::function<unsigned()> offset;
        std::function<bool()> active;
        int col;
    };
    std::vector<Block> blocks;
    int size=0;

    int append(MotionVariables* v,std::function<unsigned()> offset,std::function<bool()> active) {
        if (!v || v->Get_ndof()<=0) throw std::invalid_argument("接触面没有有效自由度。");
        for (const Block& b:blocks)
            if (b.var==v) throw std::invalid_argument("两侧接触不能使用相同的自由度。");
        blocks.push_back({v,std::move(offset),std::move(active),size});
        size+=v->Get_ndof();
        return blocks.back().col;
    }

    int addFrame(const SurfacePtr& surface) {
        auto b=surface->body;
        auto active=[b](){return b->IsActive();};
        int first=append(&b->Variables(),[b](){return b->GetOffset_w();},active);
        if (surface->modes.variables) {
            auto* vars=surface->modes.variables;
            append(vars,surface->modes.offset,[vars](){return vars->IsActive();});
        }
        return first;
    }

    int addNode(const std::shared_ptr<MotionLoadable>& node) {
        std::vector<MotionVariables*> vars;
        node->LoadableGetVariables(vars);
        if (vars.empty() || vars[0]->Get_ndof()<3 || node->LoadableGet_ndof_x()<3 || node->LoadableGet_ndof_w()<3)
            throw std::invalid_argument("线缆节点缺少三个平动自由度。");
        return append(vars[0],[node](){return node->GetSubBlockOffset(0);},
                      [node](){return node->IsSubBlockActive(0);});
    }
};

struct Pose {
    SurfacePtr surface;
    int start=0;
    int count=0;
    Vec center=Vec::Zero();
    Mat R=Mat::Identity();
    Vector q;

    void setup(Variables& vars,const SurfacePtr& s) {
        surface=s;
        start=vars.addFrame(surface);
        count=int(s->phi.cols());
    }
    void gather(Vector& u) {
        auto& b=*surface->body;
        center=b.GetPos().eigen();
        R=b.GetA();
        u.segment<3>(start)=b.GetPos_dt().eigen();
        u.segment<3>(start+3)=b.GetWvel_loc().eigen();
        if (count) {
            q=surface->modes.q();
            const Vector rate=surface->modes.qdot();
            if (q.size()!=count || rate.size()!=count || !q.allFinite())
                throw std::domain_error("接触面模态状态无效。");
            u.segment(start+6,count)=rate;
            surface->deform(q);
        }
        if (!center.allFinite() || !R.allFinite()) throw std::domain_error("接触面参考标架无效。");
    }
    Vec world(const Weights& w) const {
        return center+R*w.point(surface->tree.x);
    }
    Vec local(const Vec& p) const { return R.transpose()*(p-center); }
    Vec displacement(const Weights& w) const {
        return R*(w.point(surface->tree.x)-w.point(surface->reference));
    }

    // 速度雅可比中的力臂始终指向共同作用点。接触投影在表面上的移动不属于材料速度。
    void jacobian(Rows& J,const Weights& w,const Vec& point,double sign) const {
        J.middleCols<3>(start).diagonal().array()+=sign;
        J.middleCols<3>(start+3).noalias()-=sign*crossMatrix(point-center)*R;
        if (count) for (int i=0;i<w.size;++i)
            J.middleCols(start+6,count).noalias()+=sign*w.w[i]*R*surface->phi.middleRows<3>(3*w.row[i]);
    }

    // 向量 J 的列相对于右乘局部转角、质心和模态方向的精确导数。
    void dJacobian(Rows& out,const Weights& w,const Vec& dw,const Vec& point,const Vec& dp,
                   int col,double k,double sign) const {
        const int j=col-start;
        Vec dc=Vec::Zero(),angle=Vec::Zero();
        if (j>=0 && j<3) dc[j]=k;
        if (j>=3 && j<6) angle[j-3]=k;
        const Mat dR=R*crossMatrix(angle);
        out.middleCols<3>(start+3).noalias()-=sign*(crossMatrix(dp-dc)*R+crossMatrix(point-center)*dR);
        if (count) for (int i=0;i<w.size;++i)
            out.middleCols(start+6,count).noalias()+=sign*(dw[i]*R+w.w[i]*dR)*surface->phi.middleRows<3>(3*w.row[i]);
    }
};

struct Law {
    double elastic,fn,fnDepth,fnRate;
    double vn,speed,muScale,muSlope;
    Vec vt,force,traction;

    Law(const Parameters& p,double weight,double depth,const Vec& n,const Vec& v) {
        vn=n.dot(v);
        vt=v-vn*n;
        speed=vt.norm();
        elastic=weight*p.stiffness_mN_mm_n*std::pow(depth,p.exponent);
        fn=weight*EvaluateImpactNormalForce(p.stiffness_mN_mm_n,p.damping_mNs_mm,p.exponent,p.fullDepth_mm,depth,vn);
        const double z=std::min(1.,depth/p.fullDepth_mm);
        const double c=weight*p.damping_mNs_mm;
        fnDepth=fn>0.?p.exponent*elastic/depth-c*vn*6.*z*(1.-z)/p.fullDepth_mm:0.;
        fnRate=fn>0.?-c*z*z*(3.-2.*z):0.;
        // 静、动摩擦系数平滑衔接。零速用 tanh(s/a)/s 的极限，不引入任意滑动方向。
        const double inv=1./p.transition_mm_s, ratio=speed/p.sliding_mm_s;
        const double extra=(p.muStatic-p.muDynamic)*std::exp(-ratio*ratio);
        const double mu=p.muDynamic+extra;
        const double zt=speed*inv;
        double scale,slope;
        if (zt<1e-4) {
            scale=inv*(1.-zt*zt/3.);
            slope=-2.*inv*inv*inv/3.;
        } else {
            double t=std::tanh(zt);
            scale=t/speed;
            slope=(inv*(1.-t*t)-scale)/(speed*speed);
        }
        muScale=mu*scale;
        muSlope=mu*slope-2.*extra*scale/(p.sliding_mm_s*p.sliding_mm_s);
        traction=(-fn*muScale)*vt;
        force=fn*n+traction;
        if (!force.allFinite() || !std::isfinite(elastic))
            throw std::domain_error("接触力超出数值范围，请检查压入、单位和时间步。");
    }

    Vec differential(const Vec& n,const Vec& v,const Vec& dn,const Vec& dv,double dd) const {
        const double dvn=dn.dot(v)+n.dot(dv);
        const Vec dvt=dv-dvn*n-vn*dn;
        const double dfn=fnDepth*dd+fnRate*dvn;
        return dfn*(n-muScale*vt)+fn*(dn-muScale*dvt-(muSlope*vt.dot(dvt))*vt);
    }
};

// 最近点的特征在本次线性化中固定。对 Eᵀ(x−y)=0 求导，同时保留法向和材料权重的变化。
struct Projection {
    Mat edges=Mat::Zero(),dual=Mat::Zero();
    Rows edgeJ[2];
    int dim;

    Projection(const Pose& b,const Weights& w,int dofs):dim(w.size-1) {
        for (int j=0;j<dim;++j) {
            const Weights v0=Weights::vertex(w.row[0]), vi=Weights::vertex(w.row[1+j]);
            const Vec y0=b.world(v0), yi=b.world(vi);
            edges.col(j)=yi-y0;
            edgeJ[j]=Rows::Zero(3,dofs);
            b.jacobian(edgeJ[j],vi,yi,1.);
            b.jacobian(edgeJ[j],v0,y0,-1.);
        }
        if (dim==2) {
            const Vec n=edges.col(0).cross(edges.col(1));
            dual.col(0)=edges.col(1).cross(n)/n.squaredNorm();
            dual.col(1)=n.cross(edges.col(0))/n.squaredNorm();
        } else if (dim==1) dual.col(0)=edges.col(0)/edges.col(0).squaredNorm();
    }

    void differential(int col,double k,const Vec& dx,const Vec& n,double distance,
                      Vec& dw,Vec& dyShift,Vec& dn) const {
        Vec a=Vec::Zero();
        for (int j=0;j<dim;++j) a[j]=k*n.dot(edgeJ[j].col(col));
        const Vec turn=dual*a;
        const Vec delta=dual.transpose()*(dx+distance*turn);
        dw=Vec(-delta[0]-delta[1],delta[0],delta[1]);
        dyShift=edges*delta;
        if (dim==2 || distance==0.) dn=-turn;
        else dn=(dx-dyShift-n*n.dot(dx))/distance;
    }
};

class Item final : public MotionPhysicsItem {
    Parameters p;
    Pose first,second;
    CableSpan cable;
    Variables vars;
    MotionKblockGeneric block;
    int left=-1,right=-1;
    Vector speed,load;
    double k=0.,r=0.;
    bool residual=false;
    Reading reading;

    void contact(const Pose* a,const Weights& wa,const Vec& x,const Pose& b,double sign,double weight,
                 double radius=0.,double fraction=0.) {
        detail::Hit hit;
        if (!b.surface->tree.query(b.local(x),radius,hit)) return;
        const Weights& wb=hit.material;
        const Vec y=b.world(wb),n=b.R*hit.normal;
        const double depth=radius-hit.distance_mm;
        Vec point=x;
        if (a) point=(x+y)*.5;
        const int size=vars.size;
        Rows H=Rows::Zero(3,size);
        if (a) a->jacobian(H,wa,point,1.);
        else {
            H.middleCols<3>(left).diagonal().setConstant(1.-fraction);
            if (right>=0) H.middleCols<3>(right).diagonal().setConstant(fraction);
        }
        b.jacobian(H,wb,point,-1.);
        const Vec v=H*speed;
        Law law(p,weight,depth,n,v);
        if (residual) load.noalias()+=H.transpose()*law.force;
        if (k!=0. || r!=0.) {
            if (law.fn==0.) return;
            Rows direct=H;
            if (a) {
                direct.middleCols<3>(a->start+3)=-crossMatrix(x-a->center)*a->R;
            }
            direct.middleCols<3>(b.start+3)=crossMatrix(y-b.center)*b.R;
            const Projection projection(b,wb,size);
            Rows dH(3,size);
            for (int j=0;j<size;++j) {
                const Vec dx=k*direct.col(j);
                Vec dw,shift,dn;
                projection.differential(j,k,dx,n,hit.distance_mm,dw,shift,dn);
                // dx 为两侧冻结材料点的相对增量，目标特征的投影滑移为 shift。
                const bool onB=j>=b.start && j<b.start+6+b.count;
                Vec ds=Vec::Zero();
                if (!onB) ds=dx;
                Vec dp=ds;
                if (a) dp=ds+.5*(shift-dx);
                dH.setZero();
                if (a) a->dJacobian(dH,wa,Vec::Zero(),point,dp,j,k,1.);
                b.dJacobian(dH,wb,dw,point,dp,j,k,-1.);
                const Vec dv=dH*speed+r*H.col(j);
                const Vec df=law.differential(n,v,dn,dv,-n.dot(dx));
                block.Get_K().col(j).noalias()-=H.transpose()*df+dH.transpose()*law.force;
            }
            return;
        }
        if (residual) return;
        ++reading.count;
        reading.totalDepth_mm+=depth;
        reading.force_mN+=sign*law.force;
        reading.tangent_mN+=sign*law.traction;
        reading.normal_mN+=law.fn;
        reading.friction_mN+=law.traction.norm();
        reading.power_mNmm_s+=law.force.dot(v);
        reading.loss_mNmm_s+=(law.elastic-law.fn)*law.vn-law.traction.dot(law.vt);
        reading.elasticEnergy_mNmm+=law.elastic*depth/(p.exponent+1.);
        if (depth>reading.depth_mm) {
            reading.depth_mm=depth;
            reading.point_mm=point;
            reading.normal=sign*n;
            reading.slip_mm_s=law.speed;
            Vec u=Vec::Zero();
            if (a) u=a->displacement(wa);
            const Vec z=b.displacement(wb);
            reading.displacementA_mm=sign>0.?u:z;
            reading.displacementB_mm=sign>0.?z:u;
        }
    }

    void pass(const Pose& a,const Pose& b,double sign,double weight) {
        const auto& tree=a.surface->tree;
        for (int i:tree.vertices) {
            auto w=Weights::vertex(i);
            contact(&a,w,a.world(w),b,sign,weight);
        }
        // 每片补一个内部点，覆盖两张平行平面在棱线上恰好重合的情况。
        for (const auto& face:tree.faces) {
            auto w=Weights::face(face,1./3.,1./3.);
            contact(&a,w,a.world(w),b,sign,weight);
        }
    }

    Vec node(const std::shared_ptr<MotionLoadable>& item,int start) {
        MotionState x(item->LoadableGet_ndof_x(),nullptr);
        MotionStateDelta w(item->LoadableGet_ndof_w(),nullptr);
        item->LoadableGetStateBlock_x(0,x);
        item->LoadableGetStateBlock_w(0,w);
        speed.segment<3>(start)=w.head<3>();
        if (!x.head<3>().allFinite()) throw std::domain_error("线缆接触位置无效。");
        return x.head<3>();
    }

    void evaluate(bool forces,double K,double R) {
        if (!second.surface) throw std::logic_error("接触扩展未绑定实际运动体。");
        k=K; r=R; residual=forces;
        speed.setZero();
        if (forces) load.setZero();
        reading=Reading();
        second.gather(speed);
        if (first.surface) {
            first.gather(speed);
            if (!speed.allFinite()) throw std::domain_error("接触相对速度无效。");
            const auto& box=first.surface->tree.box();
            const auto& target=second.surface->tree.box();
            const Vec c=second.local(first.center+first.R*(.5*(box.lo+box.hi)));
            const Vec d=(second.R.transpose()*first.R).cwiseAbs()*(.5*(box.hi-box.lo));
            if (((c+d).array()<target.lo.array()).any() || ((c-d).array()>target.hi.array()).any()) return;
            const double factor=p.sampling==Sampling::Balanced?.5:1.;
            if (p.sampling!=Sampling::Base) pass(first,second,1.,factor);
            if (p.sampling!=Sampling::Action) pass(second,first,-1.,factor);
        } else {
            const Vec x0=node(cable.first,left);
            const Vec x1=cable.second?node(cable.second,right):x0;
            if (!speed.allFinite()) throw std::domain_error("线缆接触速度无效。");
            const double weight=cable.second?cable.installation_mm/cable.intervals:1.;
            for (int i=0;i<cable.intervals;++i) {
                const double t=cable.second?(i+.5)/cable.intervals:0.;
                contact(nullptr,Weights(),x0+t*(x1-x0),second,1.,weight,cable.radius_mm,t);
            }
        }
    }

  public:
    explicit Item(const ExtensionComponentSpec& spec) {
        SetNameString(spec.id);
        p.stiffness_mN_mm_n=spec.RequireScalar("stiffness_mN_mm_n");
        p.damping_mNs_mm=spec.RequireScalar("damping_mNs_mm");
        p.exponent=spec.RequireScalar("exponent");
        p.fullDepth_mm=spec.RequireScalar("fullDepth_mm");
        p.muStatic=spec.RequireScalar("muStatic");
        p.muDynamic=spec.RequireScalar("muDynamic");
        p.transition_mm_s=spec.RequireScalar("transition_mm_s");
        p.sliding_mm_s=spec.RequireScalar("sliding_mm_s");
        const std::string side=spec.GetStringOr("sampling","Balanced");
        if (side=="Action") p.sampling=Sampling::Action;
        else if (side=="Base") p.sampling=Sampling::Base;
        else if (side!="Balanced") throw std::invalid_argument("接触采样方向无效。");
        if (p.stiffness_mN_mm_n<=0. || p.exponent<=0. || p.damping_mNs_mm<0. || p.fullDepth_mm<=0.)
            throw std::invalid_argument("接触刚度、指数和阻尼渐入深度须为正，阻尼须非负。");
        if (p.muStatic<0. || p.muDynamic<0. || p.transition_mm_s<=0. || p.sliding_mm_s<=0.)
            throw std::invalid_argument("摩擦系数须非负，摩擦过渡速度须为正。");
    }

    void bind(const SurfacePtr& a,const SurfacePtr& b,const CableSpan& span) {
        if (!b || (!a && !span.first) || (a && a->body==b->body))
            throw std::invalid_argument("请选择两个不同的有效接触对象。");
        if (a) first.setup(vars,a);
        else {
            cable=span;
            if (!(cable.radius_mm>0.) || !std::isfinite(cable.radius_mm) ||
                (cable.second && (!(cable.installation_mm>0.) || !std::isfinite(cable.installation_mm))) ||
                cable.intervals<1 || cable.intervals>65536 || (!cable.second && cable.intervals!=1))
                throw std::invalid_argument("线缆接触半径、安装长度或采样数无效。");
            left=vars.addNode(cable.first);
            if (cable.second) right=vars.addNode(cable.second);
        }
        second.setup(vars,b);
        speed.resize(vars.size); load.resize(vars.size);
        std::vector<MotionVariables*> blocks;
        for (const auto& entry:vars.blocks) blocks.push_back(entry.var);
        block.SetVariables(blocks);
        block.Get_K().setZero();
    }

    Item* Clone() const override {
        auto* clone=new Item(*this);
        return clone;
    }

    void InjectKRMmatrices(MotionSystemDescriptor& d) override {
        d.InsertKblock(&block);
    }
    void IntLoadResidual_F(const unsigned int,MotionVectorDynamic<>& f,const double scale) override {
        evaluate(true,0.,0.);
        for (const auto& entry:vars.blocks) if (entry.active()) {
            const int n=entry.var->Get_ndof();
            const auto off=entry.offset();
            if (off+unsigned(n)>unsigned(f.size())) throw std::logic_error("接触残差自由度超出范围。");
            f.segment(off,n)+=scale*load.segment(entry.col,n);
        }
    }
    void KRMmatricesLoad(double K,double R,double) override {
        block.Get_K().setZero();
        if (K!=0. || R!=0.) evaluate(false,K,R);
    }
    Reading sample() {
        evaluate(false,0.,0.);
        return reading;
    }
};

void buildComponent(MotionSystem& sys,const ExtensionComponentSpec& spec) {
    sys.AddOtherPhysicsItem(std::make_shared<Item>(spec));
}
MOTION_REGISTER_EXTENSION("FLEX_SURFACE_CONTACT",buildComponent);

// 输出总线按通道名有序采样。同一帧的首项 ActivePoints 生成只读快照，其他分量不重新搜索、施力或积分。
void channels(MotionSystem& sys,const std::string& id,const std::shared_ptr<Item>& item) {
    auto frame=std::make_shared<Reading>();
    sys.RegisterOutputChannel(id+".ActivePoints","1",
        [frame,item](const MotionSystem&,double) { *frame=item->sample(); return double(frame->count); },
        "压入采样点数");
    auto scalar=[&](const std::string& name,const char* unit,double Reading::*field,const char* label) {
        sys.RegisterOutputChannel(id+"."+name,unit,
            [frame,field](const MotionSystem&,double) { return (*frame).*field; },label);
    };
    auto vector=[&](const std::string& name,const char* unit,Vec Reading::*field,const char* label) {
        for (int i=0;i<3;++i) {
            const std::string axis(1,"XYZ"[i]);
            sys.RegisterOutputChannel(id+"."+name+"."+axis,unit,
                [frame,field,i](const MotionSystem&,double) { return ((*frame).*field)[i]; },std::string(label)+axis);
        }
    };
    scalar("NormalForce_mN","mN",&Reading::normal_mN,"法向力之和");
    scalar("FrictionForce_mN","mN",&Reading::friction_mN,"摩擦力大小之和");
    scalar("Penetration_mm","mm",&Reading::depth_mm,"最大压入");
    scalar("Slip_mm_s","mm/s",&Reading::slip_mm_s,"最大压入处滑速");
    scalar("Loss_mNmm_s","mN*mm/s",&Reading::loss_mNmm_s,"接触耗散功率");
    scalar("Power_mNmm_s","mN*mm/s",&Reading::power_mNmm_s,"接触对两侧做功功率");
    scalar("ElasticEnergy_mNmm","mN*mm",&Reading::elasticEnergy_mNmm,"接触弹性势能");
    vector("ContactForce_mN","mN",&Reading::force_mN,"动作侧合力 ");
    vector("TangentForce_mN","mN",&Reading::tangent_mN,"动作侧摩擦合力 ");
    vector("Point_mm","mm",&Reading::point_mm,"最大压入处作用点 ");
    vector("Normal","1",&Reading::normal,"最大压入处动作侧法向 ");
    vector("ElasticA_mm","mm",&Reading::displacementA_mm,"动作侧接触点弹性位移 ");
    vector("ElasticB_mm","mm",&Reading::displacementB_mm,"基准侧接触点弹性位移 ");
}

Pair install(MotionSystem& sys,const std::string& id,const SurfacePtr& a,const SurfacePtr& b,
             const CableSpan& cable,const Parameters& p) {
    if (id.empty() || sys.extensions_map.count(id))
        throw std::invalid_argument("接触标识为空或已被使用。");
    ExtensionComponentSpec spec;
    spec.id=id;
    spec.type="FLEX_SURFACE_CONTACT";
    if (a) spec.bodies.push_back(a->body->GetNameString());
    if (b) spec.bodies.push_back(b->body->GetNameString());
    spec.scalar_params={{"stiffness_mN_mm_n",p.stiffness_mN_mm_n},{"damping_mNs_mm",p.damping_mNs_mm},
                        {"exponent",p.exponent},{"fullDepth_mm",p.fullDepth_mm},
                        {"muStatic",p.muStatic},{"muDynamic",p.muDynamic},
                        {"transition_mm_s",p.transition_mm_s},{"sliding_mm_s",p.sliding_mm_s}};
    spec.string_params["sampling"]=p.sampling==Sampling::Action?"Action":
                                   p.sampling==Sampling::Base?"Base":"Balanced";
    // 模态缩减和线缆离散在主系统构建之后完成。仅提交本次扩展，不能重复装配已有元件。
    decltype(sys.extensions_map) existing;
    existing.swap(sys.extensions_map);
    std::shared_ptr<Item> item;
    try {
        sys.extensions_map.emplace(id,spec);
        MotionExtensionRegistry::Instance().BuildAll(sys);
        item=std::dynamic_pointer_cast<Item>(sys.Get_otherphysicslist().back());
        if (!item) throw std::logic_error("接触扩展构建失败。");
        item->bind(a,b,cable);
    } catch (...) {
        existing.swap(sys.extensions_map);
        if (item) sys.RemoveOtherPhysicsItem(item);
        throw;
    }
    existing.swap(sys.extensions_map);
    sys.extensions_map.emplace(id,std::move(spec));
    if (a) channels(sys,id,item);
    return Pair{[item]() { return item->sample(); }};
}

} // namespace

Pair addPair(MotionSystem& sys,const std::string& id,const SurfacePtr& a,const SurfacePtr& b,const Parameters& p) {
    return install(sys,id,a,b,CableSpan(),p);
}

Pair addCableContact(MotionSystem& sys,const std::string& id,const CableSpan& cable,
                     const SurfacePtr& b,const Parameters& p) {
    return install(sys,id,{},b,cable,p);
}

} // namespace flex_contact
} // namespace motion
