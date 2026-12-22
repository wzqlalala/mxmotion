#include "NativeAerodynamics.h"
#include "NativeEvaluationError.h"
#include "NativePhysicalInput.h"
#include "motion/functions/Function_Base.h"
#include <Eigen/Geometry>
#include <QJsonArray>
#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace MotionOcc {
namespace {
using namespace MxPluginSdk;
using Vector=Eigen::Vector3d;
Vector vector(const Vec3& v) {return {v[0],v[1],v[2]};}
Vec3 array(const Vector& v) {return {v.x(),v.y(),v.z()};}
[[noreturn]] void reject(const QString& message) {throw std::invalid_argument(message.toStdString());}
double finiteValue(QJsonValue value,const QString& label) {
    if(!value.isDouble() || !std::isfinite(value.toDouble())) reject("请填写有效的"+label+"。");
    return value.toDouble();
}
Vector point(QJsonValue value,const QString& label) {
    const auto v=value.toObject();
    return {finiteValue(v["x"],label+" X"),finiteValue(v["y"],label+" Y"),finiteValue(v["z"],label+" Z")};
}
struct Polar {double alpha,cl,cd;};
class AerodynamicLaw final : public IBodyLoadLaw {
public:
    AerodynamicLaw(const NativeMotionDocument& doc,const QJsonObject& row) {
        const auto cfg=row["aerodynamics"].toObject();
        origin=point(row["actionPoint"],"气动力作用点");
        normal=point(row["direction"],"升力参考法向");
        if(normal.norm()<1.e-12 || !std::isfinite(normal.norm())) reject("升力参考法向不能为零或超出数值范围。");
        normal.normalize();
        density=finiteValue(cfg["densityKgM3"],"空气密度");
        area=finiteValue(cfg["referenceAreaM2"],"参考面积");
        wind=point(cfg["windMS"],"全局来流速度");
        if(density<=0. || area<=0.) reject("空气密度和参考面积必须大于零。");
        if(row.contains("pressureFace")) {
            const auto cadArea=row["pressureAreaMm2"].toDouble()*1.e-6;
            if(!(cadArea>0.) || std::abs(cadArea-area)>1.e-9*area) reject("参考面已改变，请重新拾取受力面。");
        }
        if(cfg.contains("polar") && !cfg["polar"].isArray()) reject("气动系数表格式无效。");
        for(const auto& v:cfg["polar"].toArray()) {
            const auto r=v.toArray();
            if(r.size()!=3) reject("系数表每行需要攻角、升力系数和阻力系数。");
            Polar p{finiteValue(r[0],"攻角"),finiteValue(r[1],"升力系数"),finiteValue(r[2],"阻力系数")};
            if(p.alpha < -90. || p.alpha > 90. || (!table.empty() && p.alpha<=table.back().alpha))
                reject("系数表攻角应在 −90° 至 90° 内严格递增。");
            if(p.cd<0.) reject("阻力系数不能为负。");
            table.push_back(p);
        }
        if(table.size()==1) reject("气动系数表至少需要两个攻角。");
        if(table.empty()) {
            cl=finiteValue(cfg["cl"],"升力系数");cd=finiteValue(cfg["cd"],"阻力系数");
            if(cd<0.) reject("阻力系数不能为负。");
        }
        const auto scaleText=cfg.value("windScale").toString("1").trimmed();
        if(scaleText.isEmpty() || (cfg.contains("windScale") && !cfg["windScale"].isString()))
            reject("来流倍率应为无量纲函数。");
        if(scaleText!="1") {
            QString error;
            if(!checkPhysicalInput(scaleText,"1",doc,&error,nullptr,false)) reject("来流倍率应为无量纲时间函数。"+error);
            try {
                multiplier=nativeTrajectoryFunction(doc,row,{},scaleText,"1");
                if(!std::isfinite(multiplier->Get_y(0.))) reject("来流倍率在起始时刻无效。");
            } catch(NativeEvaluationError& ex) {
                ex.collection="vectorForces";
                throw;
            }
        }
    }

    bool evaluate(const BodyLoadFrame& state,BodyLoadResult& out,QString& error) const override {
        const auto& r=state.relativeRotation;
        const Eigen::Quaterniond rot(r[0],r[1],r[2],r[3]);
        const Vector arm=rot*(origin-vector(state.initialCenterMm));
        const Vector n=rot*normal;
        const Vector speedAtPoint=vector(state.velocityMmS)+vector(state.omegaRadS).cross(arm);
        double scale=1.;
        if(multiplier) {
            // 共用的时间函数默认归属控制输入。气动力与控制输入可能编号相同。
            try {scale=multiplier->Get_y(state.seconds);}
            catch(NativeEvaluationError& ex) {
                ex.collection="vectorForces";
                throw;
            }
        }
        const Vector rel=scale*wind-1.e-3*speedAtPoint;
        const double speed=rel.norm();
        if(!std::isfinite(speed)) {error="相对来流速度无效。";return false;}
        double angle=0.,cL=cl,cD=cd;
        const double q=.5*density*speed*speed;
        Vector force=Vector::Zero();
        if(speed>1.e-12) {
            const Vector d=rel/speed;
            const double proj=std::clamp(d.dot(n),-1.,1.);
            angle=std::asin(-proj)*(180./3.14159265358979323846);
            if(!table.empty()) {
                if(angle<table.front().alpha-1.e-9 || angle>table.back().alpha+1.e-9) {
                    error=QString("攻角 %1° 超出系数表范围 %2° 至 %3°，请补充对应的气动数据。")
                        .arg(angle,0,'g',8).arg(table.front().alpha).arg(table.back().alpha);
                    return false;
                }
                auto upper=std::lower_bound(table.begin()+1,table.end(),angle,[](const Polar& p,double a){return p.alpha<a;});
                if(upper==table.end()) --upper;
                const auto& b=*upper;const auto& a=*(upper-1);
                const double t=std::clamp((angle-a.alpha)/(b.alpha-a.alpha),0.,1.);
                cL=a.cl+(b.cl-a.cl)*t;cD=a.cd+(b.cd-a.cd)*t;
            }
            const Vector lift=n-d*proj;
            if(lift.squaredNorm()<=1.e-20 && std::abs(cL)>1.e-12) {
                error="来流平行于升力参考法向，无法确定升力方向。请调整法向，或在该攻角设置零升力系数。";
                return false;
            }
            force=q*area*cD*d;
            if(std::abs(cL)>1.e-12) force+=q*area*cL*lift.normalized();
        } else {cL=0.;cD=0.;}
        const Vector p=vector(state.centerMm)+arm;
        const Vector torque=arm.cross(force);
        out.pointMm=array(p);out.forceN=array(force);
        // 引擎在作用点添加力臂矩，这里只写独立力偶，避免二次计入。
        out.momentNmm={};
        out.outputs={speed,q,angle,cL,cD,q*area*cL,q*area*cD,force.norm(),force.x(),force.y(),force.z(),
                     torque.x(),torque.y(),torque.z(),p.x(),p.y(),p.z(),rel.x(),rel.y(),rel.z()};
        return true;
    }
private:
    Vector origin,normal,wind;
    double density=0,area=0,cl=0,cd=0;
    std::vector<Polar> table;
    std::shared_ptr<motion::MotionFunction> multiplier;
};
}

MxPluginSdk::BodyLoadDefinition aerodynamicDefinition(const NativeMotionDocument& doc,const QJsonObject& row,bool build) {
    MxPluginSdk::BodyLoadDefinition d;
    d.collection="vectorForces";d.prefix="VF";d.group="气动力";
    d.id=row.value("id").toInt(-1);d.bodyId=row.value("bodyId").toInt(-1);
    d.name=row["name"].toString(QString("气动力 %1").arg(d.id));
    d.fields={{"AirSpeed","相对风速","m/s"},{"DynamicPressure","动压","Pa"},{"Incidence","攻角","°"},
              {"Cl","升力系数","1"},{"Cd","阻力系数","1"},{"Lift","升力","N"},{"Drag","阻力","N"},
              {"Magnitude","气动合力","N"},{"Fx","气动力 X","N"},{"Fy","气动力 Y","N"},{"Fz","气动力 Z","N"},
              {"Mx","对质心力矩 X","N·mm"},{"My","对质心力矩 Y","N·mm"},{"Mz","对质心力矩 Z","N·mm"},
              {"PointX","作用点 X","mm"},{"PointY","作用点 Y","mm"},{"PointZ","作用点 Z","mm"},
              {"AirX","相对来流 X","m/s"},{"AirY","相对来流 Y","m/s"},{"AirZ","相对来流 Z","m/s"}};
    if(build) {
        // 未指定方向模式的旧工程一直按随体法向计算。
        if(row.contains("directionMode") && row.value("directionMode")!="BodyFixed")
            reject(d.name+" · 气动力的升力参考法向必须随体转动，请将 directionMode 设为 BodyFixed。来流速度仍用全局坐标。");
        if(d.bodyId<0 || !doc.entity("bodies",d.bodyId).value("enabled").toBool(true) || doc.entity("bodies",d.bodyId).isEmpty())
            reject(d.name+" · 请选择有效的刚性运动体。");
        for(const auto* group:{"autoFlexBodies","importedMnfBodies"}) for(const auto& obj:doc.collection(group)) {
            auto flex=obj.toObject();
            if(flex.value("enabled").toBool(true) && flex.value("targetBodyId").toInt(-1)==d.bodyId)
                reject(d.name+" · 气动合力仅作用于刚性运动体。");
        }
        if(row.contains("velocityCurve") || row.contains("velocityCurveLaw") || row.contains("pressureMPa") ||
           row.contains("pressureExpression") || row.value("magnitudeMode")=="Expression")
            reject(d.name+" · 请移除原载荷的压力、函数或速度本构。");
        d.law=std::make_shared<AerodynamicLaw>(doc,row);
    }
    return d;
}

QString aerodynamicIssue(const NativeMotionDocument& doc,const QJsonObject& row) {
    try {
        aerodynamicDefinition(doc,row,true);
        return {};
    } catch(const std::exception& e) {return QString::fromUtf8(e.what());}
}
} // namespace MotionOcc
