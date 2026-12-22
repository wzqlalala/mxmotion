#pragma once
// 装配局部求解。几何量为 mm，角度输入为度，增量为世界系平移和弧度转角。
// 保留完整的点、线、面关系。仅在一次求解内部使用双精度位姿，不改变工程存储格式。
#include <Eigen/Geometry>
#include <Eigen/Cholesky>
#include <Eigen/LU>
#include <QMatrix4x4>
#include <QJsonArray>
#include <QJsonObject>
#include <QStringList>
#include <algorithm>
#include <cmath>
#include <limits>
#include <map>
#include <set>
#include <vector>

namespace MxGeo::AssemblyKinematics {
using V = Eigen::Vector3d;
using M = Eigen::Matrix3d;
using Dense = Eigen::MatrixXd;
using Column = Eigen::VectorXd;
using Ids = std::set<int>;
using Poses = std::map<int, QMatrix4x4>;
constexpr double radians = 0.017453292519943295;
inline V vec(QVector3D p) { return {p.x(), p.y(), p.z()}; }

enum class Kind {
    Axis, Face, Parallel, Angle, Point, PointLine, PointPlane, LinePlane,
    CylinderPair, DistanceRange, AngleRange, Slot, Align, Mirror, Midpoint
};
struct Relation {
    int a = 0, b = 0;  // 0 是不随零件移动的装配基准
    Kind kind = Kind::Axis;
    QString name;
    V p = V::Zero(), q = V::Zero(), u = V::UnitZ(), v = V::UnitZ();
    double value = 0.;
    bool opposite = false, axial = false;
    int c = 0;
    V third = V::Zero(), normal = V::UnitZ();
    V xAxis = V::UnitX(), refX = V::UnitX();
    bool lockRotation = false, reverseRoles = false, limited = false, rigidGroup = false;
    bool advanced = false;
    double lo = 0., hi = 0.;
};

// 主版与独立版均使用 STEP 初始坐标中的点、向量。只转换新增字段，不改变旧配合编号。
inline bool configureAdvanced(Relation& m,const QJsonObject& row,QString& issue){
    enum { Width=9, Symmetry, Tangent, PointOnLine, PointOnPlane, LineOnPlane, RigidGroup,
           DistanceRange, AngleRange, SlotMate, FrameAlign, EqualSpacing };
    auto bad=[&](const QString& why){issue=QStringLiteral("配合「%1」%2").arg(m.name,why);return false;};
    auto vector=[&](const char* key,V& dst){
        const auto a=row.value(QLatin1String(key)).toArray();
        if(a.size()!=3)return false;
        for(int i=0;i<3;++i){
            if(!a.at(i).isDouble())return false;
            dst[i]=a.at(i).toDouble();
        }
        return dst.allFinite();
    };
    auto transverse=[&](const char* key,const V& axis,V& dst){
        if(!vector(key,dst) || axis.norm()<1.e-9)return false;
        dst-=axis*(axis.dot(dst)/axis.squaredNorm());
        if(dst.norm()<1.e-9)return false;
        dst.normalize();return true;
    };
    auto limits=[&](){
        if(!row["min"].isDouble() || !row["max"].isDouble())return bad("缺少下限或上限。");
        m.limited=true;m.lo=row["min"].toDouble();m.hi=row["max"].toDouble();
        if(!std::isfinite(m.lo) || !std::isfinite(m.hi) || m.lo>m.hi)return bad("的下限不能超过上限。");
        return true;
    };
    const int type=row["type"].toInt(-1);
    m.advanced=type>=Width || row["lockRotation"].toBool();
    m.reverseRoles=type==Tangent && row["reverseRoles"].toBool();
    switch(type){
    case 0:
    case FrameAlign:
        m.kind=type==0?Kind::Axis:Kind::Align;
        m.lockRotation=type==FrameAlign || row["lockRotation"].toBool();
        if(m.lockRotation && (!transverse("movingX",m.u,m.xAxis) || !transverse("referenceX",m.v,m.refX)))
            return bad("的横向参考缺失或与主轴平行。");
        break;
    case Width:{
        const auto target=row["widthTarget"].toString("faces");
        if(target=="faces")m.kind=Kind::Face;
        else if(target=="axis")m.kind=Kind::LinePlane;
        else if(target=="point")m.kind=Kind::PointPlane;
        else return bad("的宽度定位对象无效。");
        const double tongue=target=="point"?0.:row["movingWidth"].toDouble(-1.);
        const double slot=row["referenceWidth"].toDouble(-1.);
        if(!std::isfinite(tongue) || !std::isfinite(slot) || tongue<0. || slot<=0. || slot<tongue-1.e-7)
            return bad("的槽宽不足或定位宽度无效。");
        const double half=std::max(0.,(slot-tongue)*.5);
        const auto mode=row["widthMode"].toString("center");
        if(mode=="center")m.value=0.;
        else if(mode=="offset"){
            if(std::abs(m.value)>half+1.e-7)return bad("的偏置超出了可用间隙。");
        }else if(mode=="ratio"){
            if(m.value<0. || m.value>1.)return bad("的比例应在 0 至 1 之间。");
            m.value=(2.*m.value-1.)*half;
        }else if(mode=="free"){
            m.limited=true;m.lo=-half;m.hi=half;m.value=0.;
        }else return bad("的宽度定位方式无效。");
        break;
    }
    case PointOnLine: m.kind=Kind::PointLine;m.value=0.;break;
    case PointOnPlane: m.kind=Kind::PointPlane;m.value=0.;break;
    case LineOnPlane: m.kind=Kind::LinePlane;m.value=0.;break;
    case Tangent:{
        const auto kind=row["tangentKind"].toString();
        const double a=row["movingRadius"].toDouble(),b=row["referenceRadius"].toDouble();
        if(kind=="spherePlane" || kind=="cylinderPlane"){
            const double radius=m.reverseRoles?b:a;
            if(!(radius>0.) || !std::isfinite(radius))return bad("缺少有效的切触半径。");
            m.kind=kind=="spherePlane"?Kind::PointPlane:Kind::LinePlane;
            m.value=m.opposite?-radius:radius;
        }else if(kind=="cylinderCylinder"){
            if(!(a>0.) || !(b>0.))return bad("的圆柱半径必须大于零。");
            m.kind=Kind::CylinderPair;
            m.value=row["internal"].toBool()?std::abs(a-b):a+b;
            if(m.value<=1.e-8)return bad("的两个圆柱等径，不能内切。");
        }else return bad("的相切几何组合无效。");
        break;
    }
    case RigidGroup:{
        const auto tr=row["relativeTransform"].toArray();
        if(tr.size()!=16 || !std::all_of(tr.begin(),tr.end(),[](const QJsonValue& v){return v.isDouble() && std::isfinite(v.toDouble());}))
            return bad("缺少有效的相对位置。");
        M r;V t;
        for(int i=0;i<3;++i){
            for(int k=0;k<3;++k)r(i,k)=tr.at(4*i+k).toDouble();
            t[i]=tr.at(4*i+3).toDouble();
        }
        if(std::abs(r.determinant()-1.)>2.e-4 || (r.transpose()*r-M::Identity()).norm()>3.e-4 ||
           std::abs(tr.at(12).toDouble())+std::abs(tr.at(13).toDouble())+std::abs(tr.at(14).toDouble())+
           std::abs(tr.at(15).toDouble()-1.)>1.e-6)return bad("的相对位置不是刚体变换。");
        m.kind=Kind::Align;m.lockRotation=true;m.opposite=false;m.rigidGroup=true;
        m.p=V::Zero();m.q=t;m.u=V::UnitZ();m.v=r.col(2);m.xAxis=V::UnitX();m.refX=r.col(0);
        break;
    }
    case DistanceRange: m.kind=Kind::DistanceRange;if(!limits())return false;break;
    case AngleRange:
        m.kind=Kind::AngleRange;
        if(!limits())return false;
        if(m.lo<0. || m.hi>180.)return bad("的角度范围应在 0° 至 180° 之间。");
        if(m.lo==m.hi){
            m.kind=Kind::Angle;m.limited=false;
            m.value=m.opposite?180.-m.lo:m.lo;
        }
        break;
    case SlotMate:
        m.kind=Kind::Slot;
        if(!transverse("referenceX",m.v,m.refX))return bad("的槽方向缺失或与法向平行。");
        return limits();
    case Symmetry:
    case EqualSpacing:
        m.kind=type==Symmetry?Kind::Mirror:Kind::Midpoint;
        m.c=row["third"].toInt(0);
        if(m.c<0 || !vector("thirdPoint",m.third))return bad("缺少有效的第三定位点。");
        if(type==Symmetry && (!vector("thirdAxis",m.normal) || m.normal.norm()<1.e-9))
            return bad("的对称面法向无效。");
        m.normal.normalize();break;
    default:return bad("的配合类型不受支持。");
    }
    // 顶点和球心不定义法向。只规范未使用的方向，不能给被约束的轴补上虚构方向。
    if(m.kind==Kind::Mirror || m.kind==Kind::Midpoint)m.u=m.v=V::UnitZ();
    if(m.kind==Kind::PointLine || m.kind==Kind::PointPlane || m.kind==Kind::DistanceRange){
        if(m.reverseRoles)m.v=V::UnitZ();
        else m.u=V::UnitZ();
    }
    return true;
}

struct Frame {
    M r = M::Identity();
    V t = V::Zero(), center = V::Zero();
    double mobility = 1.;
    int col = -1;
    explicit Frame(const QMatrix4x4& tr = {}) {
        for (int i=0; i<3; ++i) {
            for (int j=0; j<3; ++j) r(i,j)=tr(i,j);
            t[i]=tr(i,3);
        }
    }
    V map(const V& p) const { return r*p+t; }
    QMatrix4x4 matrix() const {
        QMatrix4x4 tr;
        for (int i=0; i<3; ++i) {
            double translation=t[i];
            for (int j=0; j<3; ++j) {
                tr(i,j)=float(r(i,j));
                // 浮点回写旋转矩阵时，尽量保持所选配合特征的局部中心。
                translation+=(r(i,j)-double(tr(i,j)))*center[j];
            }
            tr(i,3)=float(translation);
        }
        return tr;
    }
    void advance(const V& delta, const V& turn) {
        // 在配合特征的局部中心处旋转。几何距世界原点很远时仍有稳定的尺度。
        const double a=turn.norm();
        if (a>0.) {
            const M w=Eigen::AngleAxisd(a,turn/a).toRotationMatrix();
            const V keep=map(center);
            r=w*r;
            t=keep-r*center;
        }
        t+=delta;
    }
};

using Frames = std::map<int,Frame>;
struct Error {
    Eigen::Matrix<double,6,1> values = Eigen::Matrix<double,6,1>::Zero();
    int n = 0;
    double length = 0., angle = 0.;
    void linear(const V& d) {
        values.segment<3>(n)=d; n+=3; length=d.norm();
    }
    void angular(const V& d,double scale) {
        values.segment<3>(n)=scale*d; n+=3; angle=d.norm()/radians;
    }
    void distance(double d){
        values[n++]=d;length=std::max(length,std::abs(d));
    }
    void turn(double d,double scale){
        values[n++]=scale*d;angle=std::max(angle,std::abs(d)/radians);
    }
};

inline M basis(const V& axis,const V& across) {
    M r;
    r.col(2)=axis.normalized();
    r.col(1)=r.col(2).cross(across).normalized();
    r.col(0)=r.col(1).cross(r.col(2));
    return r;
}
inline V rotationGap(const Relation& m,const Frame& x,const Frame& y){
    const M a=basis(x.r*m.u,x.r*m.xAxis);
    const M b=basis((m.opposite?-1.:1.)*y.r*m.v,y.r*m.refX);
    Eigen::Quaterniond q(a*b.transpose());q.normalize();
    const double sine=q.vec().norm();
    if(sine<1.e-14)return V::Zero();
    return q.vec()*((q.w()<0.?-2.:2.)*std::atan2(sine,std::abs(q.w()))/sine);
}
inline Error residual(const Relation& m,const Frame& x,const Frame& y,double scale,
                      const Frame* third=nullptr,bool probeLimits=false) {
    Error e;
    const V first=x.map(m.p),second=y.map(m.q);
    const V d=first-second;
    if (m.kind==Kind::Point) { e.linear(d); return e; }
    if(m.kind==Kind::Mirror || m.kind==Kind::Midpoint){
        const V at=third?third->map(m.third):m.third;
        if(m.kind==Kind::Midpoint)e.linear(first-(second+at)*.5);
        else {
            const V n=third?(third->r*m.normal).normalized():m.normal;
            e.linear(d+2.*n.dot(second-at)*n);
        }
        return e;
    }
    const V a=(x.r*m.u).normalized(), b=(y.r*m.v).normalized();
    // 限位内不施加等式。仅检查新配合的独立性时探测该方向是否仍可运动。
    const auto deviation=[&](double value) {
        return m.limited ? (probeLimits?value:value-std::clamp(value,m.lo,m.hi)) : value-m.value;
    };
    if(m.kind==Kind::PointLine || m.kind==Kind::LinePlane || m.kind==Kind::PointPlane || m.kind==Kind::DistanceRange){
        const V delta=m.reverseRoles?V(-d):d;
        const V axis=m.reverseRoles?a:b;
        if(m.kind==Kind::PointLine)e.linear(delta-axis*axis.dot(delta));
        else{
            e.distance(deviation(delta.dot(axis)));
            if(m.kind==Kind::LinePlane)e.turn(std::atan2(a.dot(b),a.cross(b).norm()),scale);
        }
        return e;
    }
    if(m.kind==Kind::AngleRange){
        const double current=std::atan2(a.cross(b).norm(),m.opposite?-a.dot(b):a.dot(b))/radians;
        e.turn(deviation(current)*radians,scale);return e;
    }
    if (m.kind==Kind::Angle && m.value>1.e-9 && m.value<180.-1.e-9) {
        const double gap=std::atan2(a.cross(b).norm(),a.dot(b))-m.value*radians;
        e.values[e.n++]=scale*gap;
        e.angle=std::abs(gap)/radians;
        return e;
    }
    const bool reverse=m.kind==Kind::Angle ? (m.value>90.) : m.opposite;
    if(m.lockRotation)e.angular(rotationGap(m,x,y),scale);
    else e.angular(reverse ? V(a+b) : V(a-b),scale);
    if(m.kind==Kind::Align)e.linear(d);
    if (m.kind==Kind::Axis) e.linear(d-b*(m.axial ? m.value : d.dot(b)));
    if(m.kind==Kind::Face)e.distance(deviation(d.dot(b)));
    if(m.kind==Kind::CylinderPair)e.distance((d-b*d.dot(b)).norm()-m.value);
    if(m.kind==Kind::Slot){
        const V travel=(y.r*m.refX).normalized();
        e.distance(d.dot(b));
        e.distance(d.dot(b.cross(travel)));
        e.distance(deviation(d.dot(travel)));
    }
    return e;
}

// 一个零件只与自身相接的约束项求导。中心差分在切空间进行，避免欧拉角奇点。
struct Island {
    std::vector<const Relation*> edges;
    Frames states;
    double scale=1.;
    int columns=0;
    void prepare(const Poses& poses,const Ids& locks,const Ids& preferred) {
        std::map<int,int> anchors;
        for (const auto* m:edges) {
            states[m->a].center+=m->p; ++anchors[m->a];
            states[m->b].center+=m->q; ++anchors[m->b];
            if(m->c){states[m->c].center+=m->third;++anchors[m->c];}
        }
        for (auto& item:states) {
            const int id=item.first;
            if (!id) continue;
            const V center=item.second.center/double(anchors[id]);
            item.second=Frame(poses.at(id));
            auto& f=item.second;
            f.center=center;
            if (!locks.count(id)) {
                f.col=columns; columns+=6;
                // 试拖受限时优先让其他零件跟随，最后仍严格检查几何残差。
                if (preferred.count(id)) f.mobility=0.02;
            }
        }
        for (const auto* m:edges) {
            if (m->a) scale=std::max(scale,(m->p-states.at(m->a).center).norm());
            if (m->b) scale=std::max(scale,(m->q-states.at(m->b).center).norm());
            if (m->c) scale=std::max(scale,(m->third-states.at(m->c).center).norm());
        }
        scale=std::clamp(scale,10.,10000.);
    }
    bool supported() const { return columns<=576 && edges.size()<=512; }

    double evaluate(const Frames& f,Column* values=nullptr,Dense* jac=nullptr,
                    QStringList* conflicts=nullptr,double tolerance=1.e-7,bool probeLimits=false,
                    bool freedom=false,bool stored=false) const {
        const int maxRows=int(edges.size())*6;
        if (values) values->setZero(maxRows);
        if (jac) jac->setZero(maxRows,columns);
        int row=0;
        double energy=0.;
        for (const auto* m:edges) {
            const auto& x=f.at(m->a);
            const auto& y=f.at(m->b);
            const Frame* z=m->c?&f.at(m->c):nullptr;
            const Error e=residual(*m,x,y,scale,z,probeLimits);
            if (values) values->segment(row,e.n)=e.values.head(e.n);
            double lengthTolerance=tolerance;
            if(stored && m->advanced) {
                // 数米外的零件在单精度下可能无法表示 0.0001 mm。只给回写后的线位移
                // 预留浮点舍入量，不放宽内部收敛、角度或未满足配合的判断。
                const double extent=std::max({m->p.norm(),m->q.norm(),m->third.norm(),x.t.norm(),y.t.norm()});
                lengthTolerance=std::max(tolerance,std::min(9.e-4,extent*std::numeric_limits<float>::epsilon()));
            }
            if (!e.values.allFinite() || e.angle>tolerance || e.length>lengthTolerance) {
                if (conflicts) conflicts->append(m->name);
                energy+=e.values.squaredNorm();
            }
            if (jac) {
                for (int side=0;side<(z?3:2);++side) {
                    if(side==2 && (z==&x || z==&y))continue;
                    const Frame& base=side==0?x:side==1?y:*z;
                    if (base.col<0) continue;
                    const auto shifted=[&](const Frame& next){
                        return residual(*m,side==0?next:x,side==1?next:y,scale,z==&base?&next:z,probeLimits);
                    };
                    for (int k=0;k<6;++k) {
                        const double h=1.e-6;
                        V dt=V::Zero(),w=V::Zero();
                        if (k<3) dt[k]=h*scale;
                        else w[k-3]=h;
                        Frame plus=base,minus=base;
                        plus.advance(dt,w); minus.advance(-dt,-w);
                        const auto hi=shifted(plus);
                        const auto lo=shifted(minus);
                        auto block=jac->block(row,base.col+k,e.n,1);
                        block=(hi.values-lo.values).head(e.n)*(base.mobility/(2.*h*scale));
                        if(m->limited && m->lo<m->hi){
                            const int limitRow=m->kind==Kind::LinePlane?0:e.n-1;
                            // 边界保留朝区间内部的单向自由度。夹角为 0°/180° 时用单侧差分探测范围。
                            if(freedom)block(limitRow,0)=0.;
                            else if(probeLimits && m->kind==Kind::AngleRange && std::abs(block(0,0))<1.e-9)
                                block(0,0)=(hi.values[0]-e.values[0])*(base.mobility/(h*scale));
                        }
                    }
                }
            }
            row+=e.n;
        }
        return energy;
    }

    // 同、反向恰好差 180° 和平行起始的夹角约束在一阶处退化。只调整初值，
    // 不引入新的装配约束或修改用户给定的方向和数值。
    void seed() {
        for (auto* m:edges) {
            if (m->kind==Kind::Point || m->kind==Kind::PointLine || m->kind==Kind::PointPlane ||
                m->kind==Kind::Mirror || m->kind==Kind::Midpoint || m->kind==Kind::DistanceRange) continue;
            auto& x=states.at(m->a); auto& y=states.at(m->b);
            if (x.col<0 && y.col<0) continue;
            Frame& f=x.col>=0 ? x : y;
            if(m->lockRotation){
                const V gap=rotationGap(*m,x,y);
                if(gap.norm()>3.)f.advance(V::Zero(),(x.col>=0?-1.:1.)*gap);
                continue;
            }
            const V a=(x.r*m->u).normalized(),b=(y.r*m->v).normalized();
            if(m->kind==Kind::CylinderPair){
                const V d=x.map(m->p)-y.map(m->q);
                if((d-b*d.dot(b)).norm()<1.e-8)
                    f.advance((x.col>=0?1.:-1.)*m->value*b.unitOrthogonal(),V::Zero());
            }
            if (a.cross(b).norm()>1.e-7) continue;
            const double initial=a.dot(b)<0. ? 180. : 0.;
            double desired=m->kind==Kind::Angle ? m->value : (m->opposite ? 180. : 0.);
            if(m->kind==Kind::LinePlane)desired=90.;
            if(m->kind==Kind::AngleRange)
                desired=m->opposite?180.-std::clamp(180.-initial,m->lo,m->hi):std::clamp(initial,m->lo,m->hi);
            const double diff=desired-initial;
            if (std::abs(diff)<1.e-8) continue;
            f.advance(V::Zero(),a.unitOrthogonal()*(diff*radians));
        }
    }

    bool converge() {
        if (evaluate(states)==0.) return true;
        if (!columns || !supported()) return false;
        seed();
        double damping=1.e-6;
        Column err;
        Dense j;
        for (int iter=0;iter<55;++iter) {
            const double cost=evaluate(states,&err,&j);
            if (!std::isfinite(cost) || !j.allFinite()) return false;
            if (cost==0.) return true;
            const Dense normal=j.transpose()*j;
            const Column rhs=-j.transpose()*err;
            bool accepted=false;
            for (int trial=0;trial<9;++trial) {
                Dense damped=normal;
                damped.diagonal().array()+=damping;
                const Column step=damped.ldlt().solve(rhs);
                if (!step.allFinite()) return false;
                auto candidate=states;
                for (auto& entry:candidate) {
                    auto& f=entry.second;
                    if (f.col<0) continue;
                    const V dt=step.segment<3>(f.col)*f.mobility;
                    V w=step.segment<3>(f.col+3)*(f.mobility/scale);
                    if (w.norm()>1.) w.normalize();
                    f.advance(dt,w);
                }
                const double next=evaluate(candidate);
                if (next<cost) {
                    states.swap(candidate);
                    damping=std::max(1.e-12,damping*0.2);
                    accepted=true;
                    break;
                }
                damping*=10.;
            }
            if (!accepted) break;
        }
        return evaluate(states,nullptr,nullptr,nullptr,1.e-5)==0.;
    }
};

struct Network {
    Poses poses;
    Ids fixed;
    std::vector<Relation> relations;

    bool valid(QString& issue) const {
        for (const auto& m:relations) {
            if (m.a<=0 || m.a==m.b || !poses.count(m.a) || (m.b && !poses.count(m.b)) ||
                (m.c && !poses.count(m.c)) || !m.third.allFinite() || !m.normal.allFinite() ||
                (m.limited && (!std::isfinite(m.lo) || !std::isfinite(m.hi) || m.lo>m.hi)) ||
                !m.p.allFinite() || !m.q.allFinite() || !std::isfinite(m.value) ||
                (m.kind==Kind::Angle && (m.value<0. || m.value>180.)) ||
                (m.kind!=Kind::Point && (!m.u.allFinite() || !m.v.allFinite() ||
                                         m.u.norm()<1.e-9 || m.v.norm()<1.e-9))) {
                issue=QStringLiteral("配合「%1」的实例、几何或输入值无效。").arg(m.name); return false;
            }
        }
        return true;
    }

    // 固定的支架不传递未知量。按相连的活动零件分块，避免多组独立紧固件组成大矩阵。
    std::vector<Island> partition(const Ids& locks,const Ids& preferred) const {
        std::map<int,std::vector<int>> adj;
        for (int i=0;i<int(relations.size());++i)
            for (int id:{relations[i].a,relations[i].b,relations[i].c})
                if (id && !locks.count(id)) adj[id].push_back(i);
        std::vector<Island> groups;
        std::vector<bool> used(relations.size());
        for (int seed=0;seed<int(relations.size());++seed) {
            if (used[seed]) continue;
            groups.emplace_back();
            auto& group=groups.back();
            std::vector<int> pending{seed}; used[seed]=true;
            while (!pending.empty()) {
                int i=pending.back(); pending.pop_back();
                const auto& edge=relations[i];
                group.edges.push_back(&edge);
                for (int id:{edge.a,edge.b,edge.c}) {
                    auto pos=adj.find(id);
                    if (pos==adj.end()) continue;
                    for (int next:pos->second) if (!used[next]) {
                        pending.push_back(next); used[next]=true;
                    }
                    adj.erase(pos);
                }
            }
            group.prepare(poses,locks,preferred);
        }
        return groups;
    }

    bool solve(const Ids& driven,bool drag,QString& issue,double checkTolerance=1.e-4) {
        if (!valid(issue)) return false;
        Ids locks=fixed;
        // 无约束的外部参考系按既有装配位置保持。作为操纵件时可主动带动从件。
        Ids roots;
        for (const auto& m:relations) {
            if(m.b)roots.insert(m.b);
            if(m.c)roots.insert(m.c);
        }
        for (const auto& m:relations) roots.erase(m.a);
        // 刚性组合中的主、从件均可抓取。只释放整个组合的自由参考件，固定支座始终锁定。
        Ids handles=driven;
        if(!driven.empty()){
            bool changed=true;
            while(changed){
                changed=false;
                for(const auto& m:relations)if(m.rigidGroup && m.b){
                    if(handles.count(m.a) && handles.insert(m.b).second)changed=true;
                    if(handles.count(m.b) && handles.insert(m.a).second)changed=true;
                }
            }
        }
        for (int i:roots) if (!handles.count(i)) locks.insert(i);
        for (int i:driven) if (fixed.count(i)) {
            issue=QStringLiteral("所选零件已固定，不能拖动。"); return false;
        }
        for (int mode=0;mode<=(drag && driven.size()==1 ? 1 : 0);++mode) {
            Ids pinned=locks;
            if (!mode) pinned.insert(driven.begin(),driven.end());
            Poses candidate=poses;
            QStringList problems;
            for (auto& group:partition(pinned,mode ? driven : Ids{})) {
                if (!group.supported() && group.evaluate(group.states)>0.) {
                    issue=QStringLiteral("该关联组超过交互联立求解范围，请分为较小的子装配。"); return false;
                }
                const bool converged=group.converge();
                // 存储采用单精度。必须按实际写回的姿态再次核查，诊断以原配合名称显示。
                auto final=group.states;
                for (auto& item:final) if (item.second.col>=0) {
                    candidate[item.first]=item.second.matrix();
                    item.second=Frame(candidate.at(item.first));
                }
                group.evaluate(final,nullptr,nullptr,&problems,checkTolerance,false,false,converged);
                if (!problems.isEmpty()) {
                    for (auto* m:group.edges) if (problems.size()<8 && !problems.contains(m->name))
                        problems.append(m->name);
                    break;
                }
            }
            if (problems.isEmpty()) {
                poses.swap(candidate);
                issue.clear(); return true;
            }
            issue=QStringLiteral("配合冲突或未收敛，请检查「%1」的方向、尺寸与固定条件。")
                .arg(problems.mid(0,8).join(QStringLiteral("、")));
        }
        return false;
    }

    QString freedom(int node) const {
        QString issue;
        if (!valid(issue)) return issue;
        if (fixed.count(node)) return QStringLiteral("剩余自由度 0（已固定）");
        for (auto& g:partition(fixed,{})) {
            if (!g.states.count(node)) continue;
            if (!g.supported()) return QStringLiteral("该关联组较大，请在子装配中分析自由度。");
            if (g.evaluate(g.states,nullptr,nullptr,nullptr,1.e-3)!=0.)
                return QStringLiteral("配合尚未满足，请先更新装配。");
            Dense j;
            g.evaluate(g.states,nullptr,&j,nullptr,1.e-7,false,true);
            if (!j.allFinite()) return QStringLiteral("配合几何无效，无法分析自由度。");
            // 求整个关联组的瞬时零空间，再投影到选中实例；不把别的零件的自由度计入。
            Eigen::FullPivLU<Dense> lu(j);
            lu.setThreshold(2.e-6);
            const int col=g.states.at(node).col;
            if (lu.dimensionOfKernel()==0) return QStringLiteral("剩余自由度 0（完全定位）");
            const Dense kernel=lu.kernel();
            auto rank=[](const Dense& m) {
                if (m.size()==0 || m.cwiseAbs().maxCoeff()<1.e-7) return 0;
                Eigen::FullPivLU<Dense> f(m); f.setThreshold(2.e-6);
                return int(f.rank());
            };
            const Dense local=kernel.middleRows(col,6);
            const int total=rank(local);
            const int turns=rank(local.bottomRows(3));
            QString text;
            if (total==0) text=QStringLiteral("完全定位");
            else if (total==6) {
                const bool limited=std::any_of(g.edges.begin(),g.edges.end(),[&](const Relation* m){
                    return m->limited && m->lo<m->hi && (node==m->a || node==m->b);
                });
                text=limited?QStringLiteral("可在限位内移动"):QStringLiteral("整组未固定，可整体移动");
            }
            else {
                bool axis=false;
                for (auto* rel:g.edges) if (rel->kind==Kind::Axis && (rel->a==node || rel->b==node)) {
                    const int other=rel->a==node ? rel->b : rel->a;
                    if (!other || fixed.count(other)) axis=true;
                }
                if (axis && total==2 && turns==1) text=QStringLiteral("沿轴平移、绕轴转动");
                else if (axis && total==1 && turns==1) text=QStringLiteral("绕轴转动");
                else if (axis && total==1 && turns==0) text=QStringLiteral("沿轴平移");
                else text=QStringLiteral("平移 %1，转动 %2").arg(total-turns).arg(turns);
            }
            return QStringLiteral("剩余自由度 %1（%2）").arg(total).arg(text);
        }
        return QStringLiteral("剩余自由度 6（平移 3，转动 3）");
    }
};
} // namespace MxGeo::AssemblyKinematics
