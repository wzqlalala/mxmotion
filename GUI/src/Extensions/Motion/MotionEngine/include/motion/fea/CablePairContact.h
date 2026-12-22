#pragma once
#include "motion/fea/CableLine.h"
#include "motion/fea/CableClearance.h"

namespace motion {
namespace fea {

// 圆截面直弦胶囊。每个局部最近点施加一对力，刚度按接触点计，非单位长度分布地基。
struct CablePairContactParameters {
    double radiusAMm=0., radiusBMm=0.; // 0 取各自截面外半径
    double stiffness_mN_mm=0., damping_mNs_mm=0., rampMm=.1;
    double mu=0., transitionMmS=1.;   // 共旋梁的正则化滑动摩擦，无静摩擦锁止
};

struct CablePairContactReading {
    double minGapMm=std::numeric_limits<double>::infinity();
    double depthMm=0., normalN=0., tangentialN=0., lossW=0., energyJ=0.;
    std::array<double,3> resultantN{}, pointMm{}; // A 侧合力，最小间隙处两表面中点
    std::array<double,3> oppositeN{}; // B 侧按自身节点形函数组装，自接触为段号较大的一侧
    std::size_t count=0, segmentA=0, segmentB=0; // 段号从零起
};

namespace cable_pair_detail {
using V=MotionVector<>;
using Items=std::vector<std::shared_ptr<MotionLoadable>>;
struct Node {
    V p,v,omega;
    MotionQuaternion<> rot;
};
struct Contact {
    int index[4];
    double u,v,weight[4],distance,depth,normal,vn,ramp,dramp,speed,slipScale,slipSlope;
    V n,slip,force,arm[2],velocity[4];
};

// 通用块会把所有零项也写入稀疏矩阵，令两根长梁在 QR 中完全耦合。
// 保留标准块的变量、状态与矩阵乘法，仅在叠加装配时跳过精确零。
class SparseAssembly final : public MotionKblock {
public:
    MotionKblockGeneric* source=nullptr;
    size_t GetNvars() const override {return source->GetNvars();}
    MotionMatrixRef Get_K() override {return source->Get_K();}
    void MultiplyAndAdd(MotionVectorRef r,MotionVectorConstRef x) const override {source->MultiplyAndAdd(r,x);}
    void DiagonalAdd(MotionVectorRef r) override {source->DiagonalAdd(r);}
    void Build_K(MotionSparseMatrix& storage,bool add) override {
        if (!add) {source->Build_K(storage,false);return;}
        const auto mat=Get_K();
        int row=0;
        for (size_t i=0;i<GetNvars();++i) {
            const auto vi=source->GetVariableN(int(i));
            int col=0;
            if (vi->IsActive()) for (size_t j=0;j<GetNvars();++j) {
                const auto vj=source->GetVariableN(int(j));
                if (vj->IsActive()) for (int r=0;r<vi->Get_ndof();++r) for (int c=0;c<vj->Get_ndof();++c) {
                    const double value=mat(row+r,col+c);
                    if (value!=0.) storage.SetElement(vi->GetOffset()+r,vj->GetOffset()+c,value,false);
                }
                col+=vj->Get_ndof();
            }
            row+=vi->Get_ndof();
        }
    }
};

// 一组载荷共享状态和切线块，避免逐段对分配载荷/矩阵。只对接触中的四节点写入非零列。
class Load final : public MotionLoadCustomMultiple {
    SparseAssembly sparse;
    CablePairContactParameters par;
    int na, startB;
    std::vector<Node> nodes;
    std::vector<Contact> active;

    void read(const MotionState& x,const MotionStateDelta& w) {
        int k=0, j=0;
        for (auto& a:nodes) {
            a.p=V(x(k),x(k+1),x(k+2));
            a.v=V(w(j),w(j+1),w(j+2));
            if (par.mu>0.) {
                a.rot=MotionQuaternion<>(x(k+3),x(k+4),x(k+5),x(k+6));
                a.rot.Normalize();
                a.omega=a.rot.Rotate(V(w(j+3),w(j+4),w(j+5)));
            } else a.omega=V(0.,0.,0.);
            k+=loadables[j/6]->LoadableGet_ndof_x();
            j+=6;
        }
    }

    // 内部节点只有相邻两侧均不再趋近才是局部极小。相同见证归前段，避免共享端点重复施力。
    bool owns(int i,int first,int end,double s,const V& diff) const {
        if (s==0. && i>first) return false;
        if (s==1. && i+2<end) {
            const auto next=nodes[i+2].p-nodes[i+1].p;
            if (diff.Dot(next)<-1.e-13*diff.Length()*next.Length()) return false;
        }
        return true;
    }

    void scan(CablePairContactReading* out) {
        active.clear();
        const int end=int(nodes.size());
        const double radius=par.radiusAMm+par.radiusBMm;
        auto vec=[](const V& a)->CableClearance::Vec {return {a.x(),a.y(),a.z()};};
        for (int i=0;i+1<na;++i) for (int j=startB?startB:i+2;j+1<end;++j) {
            const auto &a=nodes[i].p,&b=nodes[i+1].p,&c=nodes[j].p,&d=nodes[j+1].p;
            if (!out) {
                bool apart=false;
                for (int k=0;k<3;++k)
                    if (std::min(a[k],b[k])>std::max(c[k],d[k])+radius ||
                        std::min(c[k],d[k])>std::max(a[k],b[k])+radius) {apart=true;break;}
                if (apart) continue;
            }
            const V e=b-a,f=d-c;
            const double ee=e.Dot(e),ff=f.Dot(f);
            if (!(ee>0. && ff>0.)) throw std::domain_error("线缆接触段退化。");
            const auto z=CableClearance::detail::nearest({vec(a),vec(b),vec(c),vec(d),par.radiusAMm,par.radiusBMm,0.});
            double u=z.u,v=z.v;
            // 平行重叠时最近点不唯一，取投影重叠区中点，避免任意一端独占载荷。
            if (Vcross(e,f).Length()<=1.e-14*std::sqrt(ee*ff)) {
                const double p=(c-a).Dot(e)/ee,q=(d-a).Dot(e)/ee;
                const double lo=std::max(0.,std::min(p,q)),hi=std::min(1.,std::max(p,q));
                if (hi>lo) {u=.5*(lo+hi);v=(u-p)/(q-p);}
                else if (hi==lo && ((u==1. && i+2<na && (nodes[i+2].p-b).Dot((1.-2.*v)*f)>0.)
                                 || (v==1. && j+2<end && (nodes[j+2].p-d).Dot((1.-2.*u)*e)>0.))) continue;
            }
            const V diff=(a-c)+u*e-v*f;
            const double dist=diff.Length(), gap=dist-radius;
            if (!out && gap>=0.) continue;
            if (!(dist>1.e-12)) throw std::domain_error("线缆轴线相交，法向不唯一，请检查初值或减小步长。");
            const V n=diff/dist;
            if (out && gap<out->minGapMm) {
                out->minGapMm=gap;
                out->segmentA=i; out->segmentB=j-startB;
                out->pointMm=vec(a+u*e-(par.radiusAMm+.5*gap)*n);
            }
            if (gap>=0. || !owns(i,0,na,u,diff) || !owns(j,startB,end,v,-diff)) continue;
            Contact t{{i,i+1,j,j+1},u,v,{1.-u,u,v-1.,-v},dist,-gap};
            t.n=n;
            t.arm[0]=-(par.radiusAMm+.5*gap)*n;
            t.arm[1]=(par.radiusBMm+.5*gap)*n;
            V rel(0.,0.,0.);
            for (int k=0;k<4;++k) {
                const auto& node=nodes[t.index[k]];
                t.velocity[k]=node.v+Vcross(node.omega,t.arm[k/2]);
                rel+=t.weight[k]*t.velocity[k];
            }
            t.vn=rel.Dot(n);
            t.normal=EvaluateImpactNormalForce(par.stiffness_mN_mm,par.damping_mNs_mm,1.,par.rampMm,t.depth,t.vn);
            const double h=std::min(1.,t.depth/par.rampMm);
            t.ramp=h*h*(3.-2.*h);
            t.dramp=6.*h*(1.-h)/par.rampMm;
            t.slip=rel-t.vn*n;
            t.speed=t.slip.Length();
            const double r=t.speed/par.transitionMmS,y=std::tanh(r);
            t.slipScale=par.mu*(r>1.e-8?y/t.speed:1./par.transitionMmS);
            t.slipSlope=par.mu*(1.-y*y)/par.transitionMmS;
            t.force=t.normal*(n-t.slipScale*t.slip);
            if (out) {
                ++out->count;
                out->depthMm=std::max(out->depthMm,t.depth);
                out->normalN+=.001*t.normal;
                const double ft=t.normal*t.slipScale*t.speed;
                out->tangentialN+=.001*ft;
                out->energyJ+=.5e-6*par.stiffness_mN_mm*t.depth*t.depth;
                out->lossW+=1.e-6*((par.stiffness_mN_mm*t.depth-t.normal)*t.vn+ft*t.speed);
                for (int l=0;l<4;++l) {
                    auto& side=l<2?out->resultantN:out->oppositeN;
                    for (int k=0;k<3;++k) side[k]+=.001*(t.weight[l]*t.force[k]);
                }
            } else if (t.normal>0.) active.push_back(t);
        }
    }

    // 最近点正交条件的活动集微分。平行重叠为非光滑分支，取最小范数参数增量。
    void column(const Contact& t,int k,int axis,bool velocity,MotionMatrixRef matrix) const {
        const auto& a=nodes[t.index[k]];
        const V zero(0.,0.,0.);
        V unit=zero; unit[axis%3]=1.;
        const V dx=(!velocity && axis<3)?unit:zero;
        const V theta=axis>=3?a.rot.Rotate(unit):zero;
        const auto& b=nodes[t.index[0]];
        const V e=nodes[t.index[1]].p-b.p,f=nodes[t.index[3]].p-nodes[t.index[2]].p;
        V delta=t.weight[k]*dx;
        const double dd=t.n.Dot(delta);
        double du=0.,dv=0.;
        if (!velocity && axis<3) {
            const double ee=e.Dot(e),ff=f.Dot(f),ef=e.Dot(f);
            const double r=-e.Dot(delta)-t.distance*(k==0?-1.:k==1?1.:0.)*dx.Dot(t.n);
            const double s=f.Dot(delta)+t.distance*(k==2?-1.:k==3?1.:0.)*dx.Dot(t.n);
            const bool freeU=t.u>0. && t.u<1.,freeV=t.v>0. && t.v<1.;
            if (freeU && freeV) {
                const V cross=Vcross(e,f);
                const double det=cross.Dot(cross);
                if (det>1.e-28*ee*ff) {
                    du=(ff*r+ef*s)/det; dv=(ee*s+ef*r)/det;
                } else {
                    du=r/(ee+ff); dv=s/(ee+ff);
                }
            } else if (freeU) du=r/ee;
            else if (freeV) dv=s/ff;
            delta+=du*e-dv*f;
        }
        const V dn=(delta-dd*t.n)/t.distance;
        const double dw[4]={-du,du,dv,-dv};
        const V dr[2]={t.arm[0].Dot(t.n)*dn-.5*dd*t.n,t.arm[1].Dot(t.n)*dn+.5*dd*t.n};
        V drel=velocity && axis<3?t.weight[k]*unit:zero;
        if (axis>=3)
            drel+=t.weight[k]*Vcross(velocity?theta:Vcross(theta,a.omega),t.arm[k/2]);
        for (int l=0;l<4;++l)
            drel+=dw[l]*t.velocity[l]+t.weight[l]*Vcross(nodes[t.index[l]].omega,dr[l/2]);
        const double dvn=t.n.Dot(drel)+dn.Dot(t.slip);
        const double dfn=-(par.stiffness_mN_mm-par.damping_mNs_mm*t.dramp*t.vn)*dd
                         -par.damping_mNs_mm*t.ramp*dvn;
        const V dvt=drel-dvn*t.n-t.vn*dn;
        V dfr=t.slipScale*dvt;
        if (t.speed>0.) {
            const V dir=t.slip/t.speed;
            dfr+=(t.slipSlope-t.slipScale)*dir.Dot(dvt)*dir;
        }
        const V df=dfn*(t.n-t.slipScale*t.slip)+t.normal*(dn-dfr);
        const int col=6*t.index[k]+axis;
        for (int l=0;l<4;++l) {
            const int row=6*t.index[l];
            const V dforce=dw[l]*t.force+t.weight[l]*df;
            matrix.block(row,col,3,1)-=dforce.eigen();
            if (par.mu>0.) {
                const V arm=t.arm[l/2],force=t.weight[l]*t.force;
                V dm=Vcross(dr[l/2],force)+Vcross(arm,dforce);
                if (k==l && !velocity) dm-=Vcross(theta,Vcross(arm,force));
                matrix.block(row+3,col,3,1)-=nodes[t.index[l]].rot.RotateBack(dm).eigen();
            }
        }
    }

public:
    Load(Items& items,int countA,bool self,const CablePairContactParameters& p)
        :MotionLoadCustomMultiple(items),par(p),na(countA),startB(self?0:countA),nodes(items.size()) {}
    MotionObj* Clone() const override {
        auto copy=loadables;
        return new Load(copy,na,!startB,par);
    }
    bool IsStiff() override {return true;}
    void InjectKRMmatrices(MotionSystemDescriptor& descriptor) override {
        if (!jacobians) return;
        sparse.source=&jacobians->KRM;
        descriptor.InsertKblock(&sparse);
    }
    void LoadIntLoadResidual_Mv(MotionVectorDynamic<>&,const MotionVectorDynamic<>&,double) override {}
    void ComputeQ(MotionState* x,MotionStateDelta* w) override {
        load_Q.setZero();
        read(*x,*w);
        scan(nullptr);
        for (const auto& t:active) for (int k=0;k<4;++k) {
            const int i=t.index[k];
            const V force=t.weight[k]*t.force;
            load_Q.segment(6*i,3)+=force.eigen();
            if (par.mu>0.)
                load_Q.segment(6*i+3,3)+=nodes[i].rot.RotateBack(Vcross(t.arm[k/2],force)).eigen();
        }
    }
    void ComputeJacobian(MotionState* x,MotionStateDelta* w,MotionMatrixRef K,MotionMatrixRef R,MotionMatrixRef M) override {
        K.setZero(); R.setZero(); M.setZero();
        read(*x,*w);
        scan(nullptr);
        for (const auto& t:active) for (int k=0;k<4;++k) for (int axis=0;axis<(par.mu>0.?6:3);++axis) {
            column(t,k,axis,false,K);
            column(t,k,axis,true,R);
        }
    }
    CablePairContactReading sample() {
        MotionState x(LoadGet_ndof_x(),nullptr);
        MotionStateDelta w(LoadGet_ndof_w(),nullptr);
        LoadGetStateBlock_x(x); LoadGetStateBlock_w(w);
        read(x,w);
        CablePairContactReading out;
        scan(&out);
        return out;
    }
};
} // namespace cable_pair_detail

class CablePairContact {
    std::shared_ptr<cable_pair_detail::Load> load;
    CablePairContact()=default;
public:
    static std::shared_ptr<CablePairContact> Install(MotionSystem& system,const std::shared_ptr<MotionCableLine>& a,
                                                    const std::shared_ptr<MotionCableLine>& b,CablePairContactParameters p) {
        if (!a || !b || a->Mesh()->GetSystem()!=&system || b->Mesh()->GetSystem()!=&system)
            throw std::invalid_argument("接触线缆必须安装在当前系统中。");
        if (!p.radiusAMm) p.radiusAMm=a->Section().outerRadiusMm;
        if (!p.radiusBMm) p.radiusBMm=b->Section().outerRadiusMm;
        ValidateImpactNormalLaw(p.stiffness_mN_mm,p.damping_mNs_mm,1.,p.rampMm);
        if (!(p.stiffness_mN_mm>0. && p.radiusAMm>0. && p.radiusBMm>0. && std::isfinite(p.radiusAMm+p.radiusBMm)
              && p.mu>=0. && std::isfinite(p.mu) && p.transitionMmS>0. && std::isfinite(p.transitionMmS))
            || (a==b && p.radiusAMm!=p.radiusBMm))
            throw std::invalid_argument("请检查线缆接触半径、刚度和摩擦参数。");
        if (p.mu>0. && (a->IsAncf() || b->IsAncf()))
            throw std::invalid_argument("线间滑动摩擦需要两侧均为共旋梁。");
        cable_pair_detail::Items items;
        auto append=[&](const MotionCableLine& line) {
            for (const auto& node:line.Mesh()->GetNodes())
                items.push_back(std::dynamic_pointer_cast<MotionLoadable>(node));
        };
        append(*a);
        if (a!=b) append(*b);
        auto result=std::shared_ptr<CablePairContact>(new CablePairContact);
        result->load=std::make_shared<cable_pair_detail::Load>(items,a->Mesh()->GetNnodes(),a==b,p);
        auto container=std::make_shared<MotionLoadContainer>();
        container->Add(result->load);
        system.Add(container);
        return result;
    }
    CablePairContactReading Sample() const {return load->sample();}
};
inline void registerCablePairOutput(MotionSystem& sys,const std::shared_ptr<CablePairContact>& pair,
                                    const std::string& id) {
    if (!pair || id.empty()) throw std::invalid_argument("缺少接触对或输出标识。");
    const auto key="Cable."+id+".";
    sys.RegisterOutputChannel(key+"gap_mm","mm",
        [pair](const MotionSystem&,double){return pair->Sample().minGapMm;},"接触对最小表面净距，负数为压入");
    sys.RegisterOutputChannel(key+"normal_N","N",
        [pair](const MotionSystem&,double){return pair->Sample().normalN;},"各局部接触点法向载荷之和");
}
} // namespace fea
} // namespace motion
