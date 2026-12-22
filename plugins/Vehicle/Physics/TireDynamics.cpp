#include "Physics/TireDynamics.h"
#include <algorithm>
#include <cmath>
#include <limits>
#include <map>
#include <set>
#include <stdexcept>

namespace MxVehiclePlugin {
namespace {
using V=MxPluginSdk::Vec3;
using Rotation=std::array<double,4>;
using Frame=MxPluginSdk::BodyLoadFrame;
using Result=MxPluginSdk::BodyLoadResult;
constexpr double pi=3.14159265358979323846;
constexpr double rad=pi/180.;
constexpr double deg=180./pi;
[[noreturn]] void reject(const QString& text) {throw std::invalid_argument(text.toStdString());}
V operator+(V a,V b){return {a[0]+b[0],a[1]+b[1],a[2]+b[2]};}
V operator-(V a,V b){return {a[0]-b[0],a[1]-b[1],a[2]-b[2]};}
V operator*(V a,double x){return {a[0]*x,a[1]*x,a[2]*x};}
double dot(V a,V b){return a[0]*b[0]+a[1]*b[1]+a[2]*b[2];}
V cross(V a,V b){return {a[1]*b[2]-a[2]*b[1],a[2]*b[0]-a[0]*b[2],a[0]*b[1]-a[1]*b[0]};}
double norm(V a){return std::sqrt(dot(a,a));}
V unit(V a) {
    const double d=norm(a);
    if (!std::isfinite(d) || d<1.e-9) reject("方向向量为零或两条参考轴平行。");
    return a*(1./d);
}
V fromQt(QVector3D p){return {p.x(),p.y(),p.z()};}
V axis(const QJsonValue& field,V fallback) {
    if (field.isUndefined()) return fallback;
    const auto v=field.toArray();
    if (v.size()!=3 || !v[0].isDouble() || !v[1].isDouble() || !v[2].isDouble()) reject("方向必须包含三个数值。");
    return unit({v[0].toDouble(),v[1].toDouble(),v[2].toDouble()});
}
V rot(const Rotation& q,V v) {
    const V a={q[1],q[2],q[3]};
    return v+cross(a,v)*(2.*q[0])+cross(a,cross(a,v))*2.;
}
Rotation turn(V k,double angle) {
    k=unit(k)*std::sin(angle/2.);
    return {std::cos(angle/2.),k[0],k[1],k[2]};
}
Rotation multiply(Rotation a,Rotation b) {
    V v={a[1],a[2],a[3]},w={b[1],b[2],b[3]};
    V t=w*a[0]+v*b[0]+cross(v,w);
    return {a[0]*b[0]-dot(v,w),t[0],t[1],t[2]};
}
V projected(V v,V n){return v-n*dot(v,n);}
double angle(V a,V b,V n) {
    a=unit(projected(a,n));b=unit(projected(b,n));
    return std::atan2(dot(cross(a,b),n),dot(a,b));
}
double read(const QJsonObject& params,const QString& key,double fallback,double low=0.,double high=1.e12) {
    const auto v=params.value(key);
    const auto value=v.isUndefined()?fallback:v.toDouble(std::numeric_limits<double>::quiet_NaN());
    if (!std::isfinite(value) || value<low || value>high)
        reject(QString("参数 %1 超出范围 [%2, %3]。").arg(key).arg(low).arg(high));
    return value;
}

struct Curve {
    QString name;
    std::vector<double> x,y;
    Curve()=default;
    Curve(const QJsonArray& rows,const QString& label):name(label) {
        for (const auto& v:rows) {
            const auto a=v.toArray();
            if (a.size()!=2 || !a.at(0).isDouble() || !a.at(1).isDouble() ||
                (!x.empty() && a.at(0).toDouble()<=x.back())) reject(name+" 需要严格递增的横坐标及有效数据。");
            x.push_back(a.at(0).toDouble());y.push_back(a.at(1).toDouble());
        }
        if (x.size()==1) reject(name+" 至少需要两个数据点。");
    }
    bool active() const {return x.size()>=2;}
    static int segment(const std::vector<double>& data,double t,const QString& title) {
        if (data.size()<2 || t<data.front()-1.e-7 || t>data.back()+1.e-7)
            reject(QString("%1 输入 %2 超出已定义范围。").arg(title).arg(t,0,'g',9));
        return std::clamp(int(std::upper_bound(data.begin(),data.end(),t)-data.begin())-1,0,int(data.size())-2);
    }
    double value(double t,double* derivative=nullptr) const {
        const int l=segment(x,t,name);
        const double k=(y[l+1]-y[l])/(x[l+1]-x[l]);
        if (derivative) *derivative=k;
        return y[l]+k*(std::clamp(t,x.front(),x.back())-x[l]);
    }
};

struct Surface {
    V point,n,normalRate;
};
struct Road {
    QString kind="Plane",name="默认平面";
    V origin{},normal{0,0,1},u{1,0,0},v{0,1,0};
    double mu=.85,height=0,length=1,phase=0;
    Curve profile;
    std::vector<double> gridX,gridY,gridZ;
    Road()=default;
    explicit Road(const VehicleEntity& def) {
        const auto& p=def.params;
        name=def.name;kind=def.subType;
        origin=fromQt(def.hardpointOrigin);
        normal=kind=="Plane"?V{0,0,1}:unit(fromQt(def.axisDir));
        u=unit(projected(axis(p.value("longitudinalAxis"),{1,0,0}),normal));v=unit(cross(normal,u));
        mu=read(p,"frictionMu",.85,0,10);
        if (kind=="Sine" || kind=="Bump") {
            height=read(p,"amplitudeMm",10,-1.e5,1.e5);
            length=read(p,"wavelengthMm",1000,1.e-4);
            phase=read(p,"phaseDeg",0,-3600,3600)*rad;
        } else if (kind=="Profile") {
            profile=Curve(p.value("samples").toArray(),"不平度里程 mm");
            if (!profile.active()) reject("请导入里程与高程数据。");
        } else if (kind=="Grid") {
            const auto rows=p.value("samples").toArray();
            std::set<double> us,vs;
            std::map<std::pair<double,double>,double> heights;
            for (const auto& r:rows) {
                auto d=r.toArray();
                if (d.size()!=3 || !d[0].isDouble() || !d[1].isDouble() || !d[2].isDouble()) reject("网格需包含三列毫米坐标。");
                const double x=d[0].toDouble(),y=d[1].toDouble(),z=d[2].toDouble();
                us.insert(x);vs.insert(y);
                if (!heights.emplace(std::make_pair(x,y),z).second) reject("道面网格有重复的平面坐标。");
            }
            if (us.size()<2 || vs.size()<2 || us.size()*vs.size()!=heights.size())
                reject("道面网格至少为 2 × 2，所有纵横坐标交点都应有唯一高程。");
            gridX.assign(us.begin(),us.end());gridY.assign(vs.begin(),vs.end());
            for (double y:vs) for (double x:us) gridZ.push_back(heights.at({x,y}));
        } else if (kind!="Plane" && kind!="Incline") reject("道面类型尚未映射。请选择平面、斜面、正弦、减速带或导入高程。");
    }
    Surface at(double s,double t,V velocity={}) const {
        double z=0,du=0,dv=0,duu=0,duv=0;
        if (kind=="Sine") {
            const double k=2*pi/length, a=k*s+phase;
            z=height*std::sin(a);du=k*height*std::cos(a);
            duu=-k*k*z;
        } else if (kind=="Bump" && s>=0 && s<=length) {
            const double k=2*pi/length;
            z=.5*height*(1-std::cos(k*s));du=.5*k*height*std::sin(k*s);
            if ((s>0 || dot(velocity,u)>0) && (s<length || dot(velocity,u)<0))
                duu=.5*height*k*k*std::cos(k*s);
        } else if (kind=="Profile") z=profile.value(s,&du);
        else if (kind=="Grid") {
            const int i=Curve::segment(gridX,s,"纵向坐标 mm"),j=Curve::segment(gridY,t,"横向坐标 mm");
            const double dx=gridX[i+1]-gridX[i],dy=gridY[j+1]-gridY[j];
            const double a=(s-gridX[i])/dx,b=(t-gridY[j])/dy;
            const auto l=j*gridX.size()+i,r=l+gridX.size();
            z=(1-b)*((1-a)*gridZ[l]+a*gridZ[l+1])+b*((1-a)*gridZ[r]+a*gridZ[r+1]);
            du=((gridZ[l+1]-gridZ[l])*(1-b)+(gridZ[r+1]-gridZ[r])*b)/dx;
            dv=((gridZ[r]-gridZ[l])*(1-a)+(gridZ[r+1]-gridZ[l+1])*a)/dy;
            duv=((gridZ[r+1]-gridZ[r])-(gridZ[l+1]-gridZ[l]))/(dx*dy);
        }
        // 法向随轮心投影移动。路谱折点及网格边界取当前分段的单侧导数，不跨段差分法向跳变。
        const auto gradient=normal-u*du-v*dv;
        const auto n=unit(gradient);
        V normalRate{};
        if (duu!=0. || duv!=0.) {
            const double ds=dot(velocity,u),dt=dot(velocity,v);
            const auto gradientRate=u*(-duu*ds-duv*dt)-v*(duv*ds);
            normalRate=projected(gradientRate,n)*(1./norm(gradient));
        }
        return {origin+u*s+v*t+normal*z,n,normalRate};
    }
    Surface below(V point,V velocity) const {
        return at(dot(point-origin,u),dot(point-origin,v),velocity);
    }
};
}

QJsonObject defaultTireParameters(bool detailed) {
    QJsonObject p{{"unloadedRadiusMm",325.},{"verticalStiffnessNmm",235.},{"verticalDampingNsmm",.42},
        {"frictionScale",1.},{"regularizationMmS",100.}};
    if (detailed) {
        p["longitudinalStiffN"]=80000.;p["corneringStiffNRad"]=62000.;p["camberStiffNRad"]=6000.;
        p["trailMm"]=25.;p["rollingResistance"]=.012;p["overturningNmmRad"]=40000.;
        p["torsionNmmRad"]=120000.;p["patchRadiusMm"]=50.;
    }
    return p;
}

QJsonObject defaultRoadParameters() {
    return {{"frictionMu",.85},{"amplitudeMm",10.},{"wavelengthMm",1000.},{"phaseDeg",0.},
            {"longitudinalAxis",QJsonArray{1.,0.,0.}}};
}

const QVector<LoadField>& tireFields() {
    static const QVector<LoadField> fields={
        {"Fx","纵向力","N"},{"Fy","侧向力","N"},{"Fz","法向力","N"},
        {"Mx","接地点倾覆力矩","N·mm"},{"My","接地点滚阻力矩","N·mm"},{"Mz","接地点回正力矩","N·mm"},
        {"Deflection","法向压缩量","mm"},{"DeflectionRate","压缩速度","mm/s"},{"Contact","接触状态","1"},
        {"Slip","纵向滑移率","1"},{"Alpha","侧偏角","°"},{"Camber","外倾角","°"},{"Twist","转向扭角","°"},
        {"Vx","纵向速度","mm/s"},{"Vy","侧向速度","mm/s"},{"Spin","自转角速度","rad/s"},
        {"WorldFx","全局力 X","N"},{"WorldFy","全局力 Y","N"},{"WorldFz","全局力 Z","N"},
        {"WorldMx","全局接地矩 X","N·mm"},{"WorldMy","全局接地矩 Y","N·mm"},{"WorldMz","全局接地矩 Z","N·mm"},
        {"CenterMx","轮心矩 全局 X","N·mm"},{"CenterMy","轮心矩 全局 Y","N·mm"},{"CenterMz","轮心矩 全局 Z","N·mm"},
        {"NormalX","法向 X","1"},{"NormalY","法向 Y","1"},{"NormalZ","法向 Z","1"},
        {"ForwardX","纵向 X","1"},{"ForwardY","纵向 Y","1"},{"ForwardZ","纵向 Z","1"},
        {"LateralX","侧向 X","1"},{"LateralY","侧向 Y","1"},{"LateralZ","侧向 Z","1"},
        {"PointX","接地点 X","mm"},{"PointY","接地点 Y","mm"},{"PointZ","接地点 Z","mm"},
        {"Friction","切向力模值","N"},{"Mu","综合摩擦系数","1"},{"Utilization","摩擦利用率","1"},
        {"SideModel","侧向模型有效","1"},{"LoadedRadius","受载半径","mm"}};
    return fields;
}

namespace {
struct Tire final: MxPluginSdk::IBodyLoadLaw {
    bool detailed=false;
    Road road;
    V center0,spin0,steer;
    double radius,kz,cz,scale,regularization,kx=0,ky=0,kg=0,trail=0,rolling=0,ko=0,kt=0,patch=0;
    Curve vertical,side,twist,traction;
    explicit Tire(const VehicleEntity& tire,const QVector<VehicleEntity>& objects) {
        const auto& p=tire.params;
        const int roadId=p.value("roadId").toInt(0);
        if (roadId!=0) {
            auto item=std::find_if(objects.begin(),objects.end(),[&](const VehicleEntity& e){
                return e.id==roadId && e.kind==VehicleEntityKind::RoadProfile;});
            if (item==objects.end() || !item->enabled) reject("绑定的道面缺失或已停用，请重新指定。");
            road=Road(*item);
        }
        detailed=tire.subType=="Combined";
        if (!detailed && tire.subType!="Linear") reject("此轮胎类型尚未映射。请选择简化或联合滑移轮胎并复核参数。");
        center0=fromQt(tire.hardpointOrigin);spin0=unit(fromQt(tire.axisDir));steer=axis(p.value("steeringAxis"),{0,0,1});
        if (norm(cross(spin0,steer))<1.e-6) reject("自转轴与转向轴不能平行。");
        radius=read(p,"unloadedRadiusMm",325.,1.e-4,1.e6);
        kz=read(p,"verticalStiffnessNmm",235.,1.e-10);
        cz=read(p,"verticalDampingNsmm",.42);
        scale=read(p,"frictionScale",1.,0.,10.);
        regularization=read(p,"regularizationMmS",100.,1.e-4);
        // 缺省或空表使用参数公式。显式给出的错误类型不能隐式转成空表。
        for(const auto* key:{"verticalCurve","sideCurve","tractionCurve","twistCurve"})
            if(p.contains(key) && !p.value(key).isArray())
                reject(QString("轮胎曲线 %1 格式无效，请使用两列数据点组成的数组。").arg(key));
        vertical=Curve(p.value("verticalCurve").toArray(),"垂向曲线 压缩量 mm");
        if (vertical.active()) {
            if (vertical.x[0]!=0 || vertical.y[0]!=0 || vertical.x.back()>=radius)
                reject("垂向曲线应从 (0 mm, 0 N) 开始，压缩量须小于自由半径。");
            for (std::size_t i=1;i<vertical.y.size();++i)
                if (vertical.y[i]<=vertical.y[i-1]) reject("垂向载荷必须随压缩量严格增大。");
        }
        if (detailed) {
            kx=read(p,"longitudinalStiffN",80000.);
            ky=read(p,"corneringStiffNRad",62000.);
            kg=read(p,"camberStiffNRad",6000.);
            trail=read(p,"trailMm",25.);
            rolling=read(p,"rollingResistance",.012);
            ko=read(p,"overturningNmmRad",40000.);
            kt=read(p,"torsionNmmRad",120000.);
            patch=read(p,"patchRadiusMm",50.,1.e-6,radius);
            side=Curve(p.value("sideCurve").toArray(),"侧向曲线 侧偏角 °");
            traction=Curve(p.value("tractionCurve").toArray(),"纵向曲线 滑移率");
            twist=Curve(p.value("twistCurve").toArray(),"扭转曲线 扭角 °");
            for (const auto* c:{&side,&traction,&twist}) if (c->active() &&
                (c->x.front()>0. || c->x.back()<0. || std::abs(c->value(0.))>1.e-6))
                reject(c->name+" 必须覆盖零点并在零点通过原点。");
        } else if (!p.value("sideCurve").toArray().isEmpty() || !p.value("tractionCurve").toArray().isEmpty() ||
                   !p.value("twistCurve").toArray().isEmpty())
            reject("简化模型仅支持垂向曲线，请先移除侧向、纵向及扭转曲线，或选择联合滑移。");
    }
    double displacement(double force) const {
        if (!vertical.active()) return force/kz;
        int i=Curve::segment(vertical.y,force,"轮荷 N");
        return vertical.x[i]+(vertical.x[i+1]-vertical.x[i])*(force-vertical.y[i])/(vertical.y[i+1]-vertical.y[i]);
    }
    bool evaluate(const Frame& s,Result& out,QString& why) const override {
        try {calculate(s,out);return true;}
        catch (const std::exception& e) {why=QString::fromUtf8(e.what());return false;}
    }
    void calculate(const Frame& state,Result& out,const Surface* fixedStation=nullptr,TireFootprint* view=nullptr) const {
        out={};
        const auto q=state.relativeRotation;
        const auto offset=rot(q,center0-state.initialCenterMm);
        const auto center=state.centerMm+offset;
        const auto velocity=state.velocityMmS+cross(state.omegaRadS,offset);
        const auto spin=unit(rot(q,spin0));
        // 以轮心在基准面上的投影定位局部切平面。三维轴向投影确定接地点、载荷方向及有效半径。
        const auto patchPlane=fixedStation?*fixedStation:road.below(center,velocity);
        const auto n=patchPlane.n;
        const double ax=std::clamp(dot(spin,n),-1.,1.);
        const double lateral=norm(cross(spin,n));
        if (lateral<1.e-4) reject("自转轴接近道面法向，无法确定轮胎滚动方向。");
        const V x=unit(cross(spin,n)),y=cross(n,x);
        const double gap=dot(center-patchPlane.point,n);
        if (gap<=0.) reject("轮心已到达或穿过道面，请检查初始位置、半径或积分步长。");
        const double compression=radius*lateral-gap;
        const double camber=std::asin(ax);
        const double steerProjection=dot(steer,n);
        const bool hasSteerAngle=norm(cross(spin,steer))>=1.e-9;
        const double steerAngle=hasSteerAngle?angle(spin0,spin,steer):0.;
        const double vx=dot(velocity,x),vy=dot(velocity,y),omega=dot(state.omegaRadS,spin);
        const double r=std::min(radius,gap/lateral);
        const V arm=unit(projected(n,spin))*(-r);
        const V contactVelocity=velocity+cross(state.omegaRadS,arm);
        const double slip=-dot(contactVelocity,x)/std::max({std::abs(vx),std::abs(r*omega),regularization});
        const double alpha=std::atan2(vy,std::max(std::abs(vx),regularization));
        // 对 R |spin × n| − (center − point) · n 求导。道面采样点沿切平面运动。
        const auto dn=patchPlane.normalRate;
        const double axRate=dot(cross(state.omegaRadS,spin),n)+dot(spin,dn);
        const double rate=-dot(velocity,n)-dot(center-patchPlane.point,dn)-radius*ax*axRate/lateral;
        const double mu=road.mu*scale;
        double fz=0,fx=0,fy=0,mx=0,my=0,mz=0;
        if (compression>1.e-9) fz=std::max(0.,(vertical.active()?vertical.value(compression):kz*compression)+cz*rate);
        const bool loaded=fz>0;
        const double limit=mu*fz;
        if (loaded && limit>0.) {
            if (detailed) {
                const double moving=std::hypot(vx,vy)/regularization;
                const double staticWeight=1./(1.+moving*moving);
                const double speedWeight=1.-staticWeight;
                const double rawX=traction.active()?traction.value(slip):kx*slip;
                const double rawY=(side.active()?side.value(alpha*deg):-ky*alpha)+kg*camber*speedWeight;
                const double weight=limit/std::max(limit,std::hypot(rawX,rawY));
                fx=rawX*weight;fy=rawY*weight;
                mx=std::clamp(-ko*camber,-fz*patch,fz*patch);
                my=-rolling*fz*r*std::tanh(omega*r/regularization);
                if (!hasSteerAngle && (twist.active() || (kt>0. && std::abs(steerProjection)>1.e-9)))
                    reject("当前自转轴与转向参考轴平行，无法计算扭转力矩。");
                // 内置弹性矩沿转向参考轴，取道面法向分量。实测曲线已给出有符号的接地点 Mz。
                const double torsion=twist.active()?twist.value(steerAngle*deg):-kt*steerAngle*steerProjection;
                // 拖距位于滚动方向后方。低速过渡区连续换向，纯横移时没有纵向拖距。
                const double direction=vx/std::max(std::abs(vx),regularization);
                const double capacity=patch*std::sqrt(std::max(0.,limit*limit-fx*fx-fy*fy));
                mz=std::clamp(-trail*direction*fy*speedWeight+torsion*staticWeight,-capacity,capacity);
            } else {
                fx=-limit*std::tanh(dot(contactVelocity,x)/regularization);
            }
        }
        const V f=x*fx+y*fy+n*fz;
        const V moment=x*mx+y*my+n*mz;
        const V centerMoment=moment+cross(arm,f);
        if(view) {
            view->radiusMm=radius;view->clearanceMm=-compression;
            view->normalN=fz;view->camberDeg=camber*deg;
            view->forwardCosine=dot(x,road.u);
            view->contact=center+arm;view->normal=n;view->forward=x;
        }
        out.pointMm=loaded?center+arm:V{};
        out.forceN=f; out.momentNmm=moment;
        out.outputs={fx,fy,fz,mx,my,mz,std::max(0.,compression),compression>0?rate:0.,loaded?1.:0.,
                     loaded?slip:0.,loaded?alpha*deg:0.,camber*deg,steerAngle*deg,vx,vy,omega};
        for (const V& vector:{f,moment,centerMoment,n,x,y,out.pointMm})
            for (double value:vector) out.outputs.push_back(value);
        out.outputs<<std::hypot(fx,fy)<<mu<<(limit>0?std::hypot(fx,fy)/limit:0.)<<(detailed?1.:0.)<<(loaded?r:radius);
    }
};
}

bool tireFootprint(const VehicleEntity& tire,const QVector<VehicleEntity>& rows,TireFootprint& result,QString& error) {
    result={};error.clear();
    try {
        Tire law(tire,rows);
        Result response;
        law.calculate(Frame{},response,nullptr,&result);
        return true;
    } catch(const std::exception& ex) {
        result={};error=QString::fromUtf8(ex.what());return false;
    }
}

bool sampleRoad(const VehicleEntity& definition,bool preview,RoadSurface& out,QString& error) {
    out={};error.clear();
    try {
        Road r(definition);
        auto linspace=[](double low,double high,int intervals){
            std::vector<double> values;
            for(int i=0;i<=intervals;++i)values.push_back(low+(high-low)*(double(i)/intervals));
            return values;
        };
        auto range=[&](const std::vector<double>& axis,size_t maximum){
            if(!preview || axis.size()<=maximum)return axis;
            out.reduced=true;
            std::vector<double> values;
            for(size_t i=0;i<maximum;++i)values.push_back(axis[i*(axis.size()-1)/(maximum-1)]);
            return values;
        };
        std::vector<double> s,t;
        if(r.kind=="Grid") {
            s=range(r.gridX,257);t=range(r.gridY,33);
        } else {
            t=linspace(-300,300,4);
            if(r.kind=="Profile"){
                s=range(r.profile.x,513);
                if(!preview)t={0.};
            } else if(r.kind=="Sine") s=linspace(-r.length,r.length,192);
            else if(r.kind=="Bump") s=linspace(-.25*r.length,1.25*r.length,144);
            else s=linspace(-600,600,24);
        }
        out.columns=int(s.size());
        out.nodes.reserve(int(s.size()*t.size()));
        for(double y:t)for(double x:s) {
            const auto row=r.at(x,y);
            for(double value:row.point)if(!std::isfinite(value) || std::abs(value)>1.e10)
                reject("道面坐标超出预览范围，请检查单位和数据。");
            out.nodes.push_back({x,y,dot(row.point-r.origin,r.normal),row.point,row.n});
        }
        return true;
    } catch(const std::exception& ex) {
        error=QString::fromUtf8(ex.what());out={};return false;
    }
}

bool inspectRoad(const VehicleEntity& r,QString& error) {
    try{Road check(r);error.clear();return true;} catch (const std::exception& e){error=QString::fromUtf8(e.what());return false;}
}
bool inspectTire(const VehicleEntity& t,const QVector<VehicleEntity>& objects,QString& error) {
    try{Tire check(t,objects);error.clear();return true;} catch (const std::exception& e){error=QString::fromUtf8(e.what());return false;}
}

QJsonObject TireLoadProvider::physicalInputs(const QJsonObject& section) const {
    // 先按实际求解时的默认值和坐标精度读回。试验条件、对象显示名和文件来源都不参与整机求解。
    VehicleModelStore store;
    store.importModelJson(1,section);
    const auto rows=store.exportModelJson(1).value("entities").toArray();
    std::set<int> used;
    for (const auto& t:store.entities(1)) {
        if (t.kind!=VehicleEntityKind::TireModel || !t.enabled || !t.params.value("attachToBody").toBool()) continue;
        used.insert(t.id);
        const int road=t.params.value("roadId").toInt();
        if (road!=0) used.insert(road);
    }
    QJsonArray result;
    for (const auto& entry:rows) {
        auto row=entry.toObject();
        if (!used.count(row.value("id").toInt())) continue;
        for (const auto* key:{"name","externalFilePath","auxBodyId","secondaryBodyId"}) row.remove(key);
        auto params=row.value("params").toObject();
        params.remove("bench");
        params.remove("sourceSha256");
        row["params"]=params;
        result.append(row);
    }
    return result.isEmpty()?QJsonObject{}:QJsonObject{{"entities",result}};
}

bool TireLoadProvider::prepare(const QJsonObject& section,bool build,QVector<MxPluginSdk::BodyLoadDefinition>& items,QString& error) const {
    VehicleModelStore store;
    store.importModelJson(1,section);
    const auto& objects=store.entities(1);
    std::set<int> seen;
    for (const auto& t:objects) {
        if (!seen.insert(t.id).second) {error="车辆对象编号重复。";return false;}
        if (t.kind!=VehicleEntityKind::TireModel || !t.enabled || !t.params.value("attachToBody").toBool()) continue;
        MxPluginSdk::BodyLoadDefinition def{"tires","TY","轮胎",t.name,t.id,t.primaryBodyId,tireFields(),{}};
        if (build) {
            if (t.primaryBodyId<0) {error=t.name+" 未绑定车轮运动体。";return false;}
            try {def.law=std::make_shared<Tire>(t,objects);}
            catch (const std::exception& e){error=t.name+" · "+QString::fromUtf8(e.what());return false;}
        }
        items.push_back(def);
    }
    return true;
}

QString tireSweepHeader(const QString& mode) {
    if (mode=="Compression") return "compression_mm";
    if (mode=="SlipAngle") return "slip_angle_deg";
    if (mode=="Steering") return "steering_deg";
    if (mode=="Twist") return "twist_deg";
    if (mode=="SlipRatio") return "slip_ratio";
    return {};
}

QJsonObject TireTest::json() const {
    return {{"sweep",sweep},{"from",from},{"to",to},{"samples",samples},{"deflectionMm",deflectionMm},
            {"normalLoadN",normalLoadN},{"speedKmh",speedKmh},{"camberDeg",camberDeg},{"stationMm",stationMm},
            {"lateralMm",lateralMm},{"output",output},{"reference",reference},{"fitFrom",fitFrom},{"fitTo",fitTo}};
}
TireTest TireTest::read(const QJsonObject& p) {
    TireTest t;
    t.sweep=p["sweep"].toString(t.sweep);t.from=p["from"].toDouble(t.from);t.to=p["to"].toDouble(t.to);
    t.samples=p["samples"].toInt(t.samples);t.deflectionMm=p["deflectionMm"].toDouble(t.deflectionMm);
    t.normalLoadN=p["normalLoadN"].toDouble();t.speedKmh=p["speedKmh"].toDouble(t.speedKmh);
    t.camberDeg=p["camberDeg"].toDouble();t.stationMm=p["stationMm"].toDouble();t.lateralMm=p["lateralMm"].toDouble();
    t.output=p["output"].toString(t.output);t.reference=p["reference"].toArray();
    t.fitFrom=p["fitFrom"].toDouble(t.fitFrom);t.fitTo=p["fitTo"].toDouble(t.fitTo);
    return t;
}

namespace {
struct Fit {
    double x=0,y=0,xx=0,xy=0;
    int count=0;
    void add(double a,double b) {
        ++count;
        const double dx=a-x;
        x+=dx/count;y+=(b-y)/count;
        xx+=dx*(a-x);xy+=dx*(b-y);
    }
    double slope() const {return xx>0?xy/xx:0.;}
};
}

bool runTireTest(const VehicleEntity& spec,const QVector<VehicleEntity>& all,const TireTest& t,
                 TireTestResult& out,QString& error) {
    out={};error.clear();
    try {
        Tire law(spec,all);
        const auto key=tireSweepHeader(t.sweep);
        if (key.isEmpty()) reject("未知的单轮试验类型。");
        if (t.samples<2 || t.samples>5001 || !(t.from<t.to) || !(t.fitFrom<t.fitTo))
            reject("试验和拟合区间须递增，采样点数为 2 至 5001。");
        if (std::abs(t.camberDeg)>=80) reject("外倾角绝对值须小于 80°。");
        if (t.normalLoadN<0 || t.deflectionMm<0) reject("压缩量和轮荷不能为负。");
        if (t.sweep=="Compression" && t.from<0) reject("压缩试验从非负压缩量开始。");
        if (t.sweep=="SlipRatio" && (t.from<=-1 || t.to>=1)) reject("滑移率扫描范围应在 (−1, 1) 内。");
        if (t.sweep!="Compression" && t.sweep!="SlipRatio" && std::max(std::abs(t.from),std::abs(t.to))>=89.)
            reject("扫角范围应在 (−89°, 89°) 内。");
        const bool staticTest=t.sweep=="Compression" || t.sweep=="Twist";
        const double speed=staticTest?0:t.speedKmh/3.6*1000.;
        if (!staticTest && std::abs(speed)<=law.regularization) reject("滚动试验速度须高于低速过渡区，静止时请使用压缩或静态扭转。");
        if (!law.detailed && (t.sweep=="Twist" || t.sweep=="SlipAngle" || t.sweep=="Steering" ||
            t.output=="Fy" || t.output=="Mx" || t.output=="My" || t.output=="Mz"))
            reject("简化模型只计算法向和纵向力。侧偏、转向和力矩请使用联合滑移模型。");
        const auto surface=law.road.at(t.stationMm,t.lateralMm);
        const V n=surface.n;
        const V fwd=unit(projected(law.road.u,n)),left=cross(n,fwd);
        // 试验架以接地切平面设置车轮初始朝向，随后与整机调用同一个载荷模型。
        law.center0={};law.spin0=left;law.steer=n;
        const double fixed=t.normalLoadN>0 && t.sweep!="Compression"?law.displacement(t.normalLoadN):t.deflectionMm;
        const auto& fields=tireFields();
        out.fields=fields;
        for (int i=0;i<fields.size();++i) if (fields[i].variable==t.output) out.outputIndex=i;
        if (out.outputIndex<0) reject("请选择有效的结果分量。");
        const Curve reference(t.reference,"试验参考曲线");
        Fit fit,measured;
        for (std::size_t i=0;i<reference.x.size();++i)
            if (reference.x[i]>=t.fitFrom && reference.x[i]<=t.fitTo) measured.add(reference.x[i],reference.y[i]);
        double sum=0;
        for (int i=0;i<t.samples;++i) {
            const double x=t.from+(t.to-t.from)*i/(t.samples-1.);
            const double steer=(t.sweep=="Twist" || t.sweep=="Steering")?x*rad:0.;
            const double alpha=t.sweep=="SlipAngle"?x*rad:0.;
            const double d=t.sweep=="Compression"?x:fixed;
            const double c=std::cos(t.camberDeg*rad);
            const double dist=law.radius*c-d;
            if (dist<=0.) reject("压缩量超过当前外倾角下的可用半径。");
            Frame s;
            // 轮心在基准面上的投影固定在指定采样坐标，沿基准法向调节高度。
            s.centerMm=surface.point+law.road.normal*(dist/dot(law.road.normal,n));
            s.relativeRotation=multiply(turn(n,steer),turn(fwd,t.camberDeg*rad));
            const auto axle=rot(s.relativeRotation,left);
            const auto xdir=unit(cross(axle,n));
            s.velocityMmS=fwd*(speed*std::cos(alpha))+left*(std::abs(speed)*std::sin(alpha));
            const double vx=dot(s.velocityMmS,xdir);
            const double slip=t.sweep=="SlipRatio"?x:0.;
            if (!staticTest && std::abs(vx)<=law.regularization)
                reject("此角度的纵向车速进入低速过渡区，请缩小扫角范围或提高速度。");
            const double rolling=slip*vx>0?vx/(1.-std::abs(slip)):vx+slip*std::abs(vx);
            s.omegaRadS=axle*(rolling*c/dist);
            Result response;
            // 定站试验的速度用于相对滚动，不驱动道面采样位置随车轮前进。
            law.calculate(s,response,&surface);
            const double value=response.outputs.at(out.outputIndex);
            if (!std::isfinite(value)) reject("当前试验点输出无效。");
            out.x.push_back(x);out.samples.push_back(response.outputs);
            if (x>=t.fitFrom && x<=t.fitTo) fit.add(x,value);
            if (reference.active() && x>=reference.x.front() && x<=reference.x.back()) {
                const double diff=value-reference.value(x);
                sum+=diff*diff;++out.comparisonCount;out.maxError=std::max(out.maxError,std::abs(diff));
            }
        }
        if (reference.active() && out.comparisonCount<2) reject("参考曲线和计算结果的重合区间不足两个采样点。");
        if (out.comparisonCount) out.rmse=std::sqrt(sum/out.comparisonCount);
        out.fitCount=fit.count;out.slope=fit.slope();out.intercept=fit.y-fit.x*out.slope;
        out.referenceFitCount=measured.count;out.referenceSlope=measured.slope();
        out.description=QString("%1 · %2 · %3 km/h · %4 · 外倾 %5° · 道面里程 %6 mm · 横向 %7 mm")
            .arg(spec.name,law.road.name).arg(speed*.0036)
            .arg(t.sweep=="Compression"?"压缩扫描":QString("压缩 %1 mm").arg(fixed))
            .arg(t.camberDeg).arg(t.stationMm).arg(t.lateralMm);
        return true;
    } catch (const std::exception& e) {error=QString::fromUtf8(e.what());out={};return false;}
}

bool fitTireParameter(const TireTest& t,const TireTestResult& result,VehicleEntity& entity,QString& error) {
    error.clear();
    if (result.referenceFitCount<2) {error="拟合区间至少需要两个实测点。";return false;}
    QString key,curve;
    double gain=1.;
    if (t.sweep=="Compression" && t.output=="Fz") {key="verticalStiffnessNmm";curve="verticalCurve";}
    else if (t.sweep=="SlipAngle" && t.output=="Fy") {key="corneringStiffNRad";curve="sideCurve";gain=-deg;}
    else if (t.sweep=="Twist" && t.output=="Mz") {key="torsionNmmRad";curve="twistCurve";gain=-deg;}
    else if (t.sweep=="SlipRatio" && t.output=="Fx" && entity.subType=="Combined") {key="longitudinalStiffN";curve="tractionCurve";}
    else {error="请选择压缩与法向力、侧偏与侧向力、滑移与纵向力或静态扭转与回正力矩。";return false;}
    const double value=result.referenceSlope*gain;
    if (!(value>0 && std::isfinite(value))) {error="参考斜率与刚度符号不一致，请检查坐标方向和拟合区间。";return false;}
    entity.params.remove(curve);
    entity.params[key]=value;
    return true;
}
}
